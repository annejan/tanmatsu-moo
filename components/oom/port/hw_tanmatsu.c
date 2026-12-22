// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-only
//
// 1oom's hardware layer (src/hw.h) for the Tanmatsu, in the place of
// src/hw/sdl: start and stop, the log, the clock and the event poll. Video,
// audio and input are in hw_video.c, hw_audio.c and hw_input.c.

#include "config.h"

#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hw.h"
#include "hw_port.h"
#include "log.h"
#include "moo_tanmatsu.h"
#include "options.h"
#include "tpk_crashlog.h"

static const char TAG[] = "1oom";

const char* idstr_hw = "tanmatsu";

// No options of its own: one screen, one sound device.
const struct cmdline_options_s hw_cmdline_options[]       = {{NULL, 0, NULL, NULL, NULL, NULL}};
const struct cmdline_options_s hw_cmdline_options_extra[] = {{NULL, 0, NULL, NULL, NULL, NULL}};
const struct cfg_items_s       hw_cfg_items[]             = {CFG_ITEM_END};
const struct cfg_items_s       hw_cfg_items_extra[]       = {CFG_ITEM_END};

void hw_opt_menu_make_page_video(void) {
}

int hw_early_init(void) {
    return 0;
}

int hw_init(void) {
    if (hw_audio_init()) {
        return 12;
    }
    hw_input_start();
    return 0;
}

void hw_shutdown(void) {
    hw_audio_shutdown();
    hw_video_shutdown();
}

int hw_icon_set(const uint8_t* data, const uint8_t* pal, int w, int h) {
    (void)data;
    (void)pal;
    (void)w;
    (void)h;
    return 0;
}

// 1oom's log lines end with a line feed; ESP_LOG adds its own.
static void log_line(esp_log_level_t level, const char* msg) {
    size_t n = strlen(msg);
    while (n > 0 && (msg[n - 1] == '\n' || msg[n - 1] == '\r')) {
        n--;
    }
    if (n == 0) {
        return;
    }
    ESP_LOG_LEVEL(level, TAG, "%.*s", (int)n, msg);
}

void hw_log_message(const char* msg) {
    log_line(ESP_LOG_INFO, msg);
}

void hw_log_warning(const char* msg) {
    log_line(ESP_LOG_WARN, msg);
}

void hw_log_error(const char* msg) {
    log_line(ESP_LOG_ERROR, msg);
}

int64_t hw_get_time_us(void) {
    return esp_timer_get_time();
}

// The engine calls this in every wait loop. Upstream's SDL layer sleeps
// 10 ms here; one tick is the same.
int hw_event_handle(void) {
    tpk_crashlog_progress();
    if (moo_tanmatsu_leaving()) {
        // The power button: leave on the game task, so that the engine's
        // atexit function writes the configuration.
        exit(EXIT_SUCCESS);
    }
    hw_input_pump();
    vTaskDelay(1);
    return 0;
}
