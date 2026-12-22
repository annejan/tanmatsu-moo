// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-only
//
// Starts 1oom on its own task and gives it a way out: exit() and the power
// button go back to the launcher. The shape is tanmatsu-dethrace's
// port/dr_tanmatsu.c; the heartbeat logs free sizes only, as
// tanmatsu-fallout's heartbeat_task() does.

#include "moo_tanmatsu.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "badge_hid_host.h"
#include "bsp/device.h"
#include "bsp/power.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "hw_port.h"
#include "sdkconfig.h"
#include "tpk_crashlog.h"
#include "tpk_display.h"
#include "tpk_sdlog.h"

static const char TAG[] = "moo";

// 1oom keeps path buffers and whole game copies on the stack in places. The
// stack lives in PSRAM.
#define GAME_STACK_SIZE  (256 * 1024)
// How long the game gets to stop after the power button.
#define LEAVE_TIMEOUT_MS 5000

// src/main.c
extern int main_1oom(int argc, char** argv);

static TaskHandle_t game_handle;
static moo_fatal_fn show_error;
static atomic_bool  exiting;
static atomic_bool  leaving;

__attribute__((noreturn)) void __wrap_exit(int status);

// The functions the engine gives to atexit(): exit() below calls them, since
// it never gets to the C library's exit().
#define MAX_ATEXIT 8
static void (*atexit_fns[MAX_ATEXIT])(void);
static int  atexit_count;

int __wrap_atexit(void (*fn)(void)) {
    if (atexit_count >= MAX_ATEXIT) {
        return -1;
    }
    atexit_fns[atexit_count++] = fn;
    return 0;
}

static void game_task(void* arg) {
    (void)arg;
    static char* argv[] = {"1oom", "-data", MOO_GAME_DIR, "-user", MOO_USER_DIR, NULL};
    ESP_LOGI(TAG, "Starting 1oom, data in %s, its files in %s", MOO_GAME_DIR, MOO_USER_DIR);
    tpk_sdlog_flush();
    const int result = main_1oom(5, argv);
    ESP_LOGI(TAG, "The game returned %d", result);
    __wrap_exit(result);
}

// A failed allocation is logged at once, at most 5 lines a second
// (tanmatsu-fallout: alloc_failed()).
static void alloc_failed(size_t size, uint32_t caps, const char* function) {
    static int64_t window_us;
    static int     lines;
    const int64_t  now = esp_timer_get_time();
    if (now - window_us > 1000000) {
        window_us = now;
        lines     = 0;
    }
    if (++lines > 5) {
        return;
    }
    ESP_LOGW(TAG, "Allocation of %u bytes (caps 0x%x) failed in %s; internal %u free, PSRAM %u free", (unsigned)size,
             (unsigned)caps, function ? function : "?", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

#ifndef MOO_RELEASE
// Every few seconds: pictures, free memory and the game's stack. Free sizes
// only: walking the heap for the largest block made the panel blink in
// tanmatsu-fallout.
static void heartbeat_task(void* arg) {
    (void)arg;
    uint32_t last_shown = 0;
    int64_t  last_us    = esp_timer_get_time();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(5000));
        const int64_t       now = esp_timer_get_time();
        tpk_display_stats_t shown;
        tpk_display_get_stats(&shown);
        const float secs = (float)(now - last_us) / 1e6f;
        ESP_LOGI(TAG,
                 "alive: %.1f pictures/s made, %.1f shown; internal %u free, PSRAM %u free, game stack %u left",
                 (float)hw_video_take_frames() / secs, (float)(shown.presented - last_shown) / secs,
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                 game_handle ? (unsigned)uxTaskGetStackHighWaterMark(game_handle) : 0u);
        last_shown = shown.presented;
        last_us    = now;
        tpk_sdlog_sync();
    }
}
#endif

void moo_tanmatsu_start(moo_fatal_fn fatal) {
    show_error = fatal;
#if CONFIG_PM_ENABLE
    // The sdkconfig turns on frequency scaling. The game wants full speed.
    static esp_pm_lock_handle_t pm_lock;
    if (esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "moo", &pm_lock) == ESP_OK) {
        esp_pm_lock_acquire(pm_lock);
    }
#endif
    heap_caps_register_failed_alloc_callback(alloc_failed);

    BaseType_t res = xTaskCreatePinnedToCoreWithCaps(game_task, "moo-game", GAME_STACK_SIZE, NULL, 5, &game_handle, 0,
                                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (res != pdPASS) {
        ESP_LOGE(TAG, "Could not start the game task");
        if (show_error != NULL) {
            show_error("Not enough memory to start the game.");
        }
        moo_tanmatsu_quit();
    }
#ifndef MOO_RELEASE
    xTaskCreatePinnedToCore(heartbeat_task, "moo-heartbeat", 3072, NULL, 2, NULL, 1);
#endif
    tpk_crashlog_watch();
}

void moo_tanmatsu_quit(void) {
    // The game that stops and the power button's timer can both get here.
    static atomic_flag quitting = ATOMIC_FLAG_INIT;
    if (atomic_flag_test_and_set(&quitting)) {
        for (;;) {
            vTaskDelay(portMAX_DELAY);
        }
    }
    tpk_crashlog_pause(true);
    ESP_LOGI(TAG, "Quitting to the launcher");
    // Nothing may keep running that could hold the badge on a blank screen:
    // the sound, the last picture, USB (tanmatsu-supaplex efae91c).
    hw_audio_shutdown();
    if (!tpk_display_present_wait_ms(500)) {
        ESP_LOGW(TAG, "The last picture did not finish in 500 ms");
    }
    hw_input_stop();
    if (badge_hid_deinit() == ESP_OK) {
        bsp_power_set_usb_host_boost_enabled(false);
    }
    tpk_sdlog_flush();
    tpk_sdlog_stop();
    bsp_device_restart_to_launcher();
    for (;;) {
        vTaskDelay(portMAX_DELAY);
    }
}

// The power button: the game leaves at its next event poll
// (hw_event_handle()). A game that works out a long turn or hangs does not
// poll: this task waits, then goes. A second press wakes it at once. The
// quit runs here, never on the input task, whose stack is small.
static TaskHandle_t leave_handle;

static void leave_task(void* arg) {
    (void)arg;
    const bool pressed_again = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(LEAVE_TIMEOUT_MS)) != 0;
    if (pressed_again || !atomic_load(&exiting)) {
        if (!pressed_again) {
            ESP_LOGW(TAG, "The game did not stop in %d ms", LEAVE_TIMEOUT_MS);
        }
        moo_tanmatsu_quit();
    }
    vTaskDelete(NULL);
}

void moo_tanmatsu_leave(void) {
    if (leave_handle != NULL) {
        ESP_LOGI(TAG, "Power button again: leaving now");
        xTaskNotifyGive(leave_handle);
        return;
    }
    ESP_LOGI(TAG, "Power button: asking the game to quit");
    atomic_store(&leaving, true);
    // 8 KB: the quit flushes files and stops USB on this stack.
    if (xTaskCreatePinnedToCore(leave_task, "moo-leave", 8192, NULL, 7, &leave_handle, 1) != pdPASS) {
        leave_handle = NULL;
    }
}

bool moo_tanmatsu_leaving(void) {
    return atomic_load(&leaving);
}

// The engine calls exit() when the player quits and after a fatal error
// (log_fatal_and_die()). Linked with -Wl,--wrap=exit.
__attribute__((noreturn)) void __wrap_exit(int status) {
    static TaskHandle_t exit_task;
    ESP_LOGI(TAG, "exit(%d)", status);
    if (atomic_exchange(&exiting, true)) {
        if (xTaskGetCurrentTaskHandle() == exit_task) {
            // exit() from inside an atexit function: no more of them.
            moo_tanmatsu_quit();
        }
        for (;;) {
            vTaskDelay(portMAX_DELAY);
        }
    }
    exit_task = xTaskGetCurrentTaskHandle();
    tpk_crashlog_pause(true);
    // Last given, first called: the engine's main_shutdown() writes the
    // configuration and stops the hardware layer.
    while (atexit_count > 0) {
        atexit_fns[--atexit_count]();
    }
    if (status != 0 && show_error != NULL && !atomic_load(&leaving)) {
        tpk_sdlog_flush();
        tpk_display_present_wait_ms(500);
        hw_input_stop();
        // Waits for a key and goes to the launcher.
        show_error("Master of Orion stopped with an error.\n\nSee log.txt in the folder /1oom\non the SD card.");
    }
    moo_tanmatsu_quit();
}
