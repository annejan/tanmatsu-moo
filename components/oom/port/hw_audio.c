// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-only
//
// 1oom's audio functions (src/hw.h) for the Tanmatsu.
//
// Sound effects: 1oom converts each VOC from SOUNDFX.LBX to 16-bit stereo at
// half the codec's rate (fmt_sfx_convert()), and one effect plays at a time,
// as upstream's SDL layer does on its one mixer channel. The port kit's
// audio task pulls blocks from mix().
//
// Music: not yet. The game's music is XMIDI for an OPL card, and that needs
// a synthesizer whose licence fits GPL-2.0-only (NOTES.md).

#include "config.h"

#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "fmt_sfx.h"
#include "freertos/FreeRTOS.h"
#include "hw.h"
#include "hw_port.h"
#include "lib.h"
#include "log.h"
#include "options.h"
#include "tpk_audio.h"

static const char TAG[] = "moo-audio";

// The effects are kept at half the codec's rate: a quarter of the memory
// (about 3 MB instead of 11), and the sources are 11 kHz and lower.
#define SFX_RATE (TPK_AUDIO_SAMPLE_RATE / 2)

typedef struct {
    int16_t* data;    // stereo frames at SFX_RATE
    uint32_t frames;
} sfx_t;

static sfx_t* sfxtbl;
static int    sfx_num;
static bool   audio_started;

// The one voice. The game task writes it, the audio task plays it.
static portMUX_TYPE voice_lock = portMUX_INITIALIZER_UNLOCKED;
static struct {
    const int16_t* data;
    uint32_t       frames;
    uint32_t       pos;       // in codec frames: two for each source frame
    uint32_t       serial;    // changes when the game task writes the voice
    int            index;
} voice = {.index = -1};
static volatile int sfx_volume = 128;  // 0..128

static void mix(int16_t* samples, int frames) {
    portENTER_CRITICAL(&voice_lock);
    const int16_t* data   = voice.data;
    const uint32_t total  = voice.frames * 2;
    uint32_t       pos    = voice.pos;
    const uint32_t serial = voice.serial;
    portEXIT_CRITICAL(&voice_lock);

    const int vol = sfx_volume;
    int       i   = 0;
    if (data != NULL) {
        for (; i < frames && pos < total; i++, pos++) {
            const int16_t* s   = &data[(pos >> 1) * 2];
            samples[i * 2]     = (int16_t)((s[0] * vol) >> 7);
            samples[i * 2 + 1] = (int16_t)((s[1] * vol) >> 7);
        }
    }
    if (i < frames) {
        memset(&samples[i * 2], 0, (size_t)(frames - i) * 2 * sizeof(int16_t));
    }

    portENTER_CRITICAL(&voice_lock);
    if (voice.serial == serial) {
        voice.pos = pos;
        if (data != NULL && pos >= total) {
            voice.data  = NULL;
            voice.index = -1;
        }
    }
    portEXIT_CRITICAL(&voice_lock);
}

static void voice_set(int index, const int16_t* data, uint32_t frames) {
    portENTER_CRITICAL(&voice_lock);
    voice.data   = data;
    voice.frames = frames;
    voice.pos    = 0;
    voice.index  = index;
    voice.serial++;
    portEXIT_CRITICAL(&voice_lock);
}

int hw_audio_init(void) {
    if (!opt_audio_enabled) {
        return 0;
    }
    sfx_volume = opt_sfx_volume;
    if (tpk_audio_start(mix) != ESP_OK) {
        ESP_LOGW(TAG, "The sound did not start");
        return 0;  // the game plays without
    }
    audio_started = true;
    return 0;
}

void hw_audio_shutdown(void) {
    if (audio_started) {
        audio_started = false;
        voice_set(-1, NULL, 0);
        tpk_audio_stop();
    }
}

// --- music: none yet ---

int hw_audio_music_init(int mus_index, const uint8_t* data, uint32_t len) {
    (void)mus_index;
    (void)data;
    (void)len;
    return 0;
}

void hw_audio_music_release(int mus_index) {
    (void)mus_index;
}

void hw_audio_music_play(int mus_index) {
    (void)mus_index;
}

void hw_audio_music_fadeout(void) {
}

void hw_audio_music_stop(void) {
}

bool hw_audio_music_volume(int volume) {
    if (volume < 0) {
        volume = 0;
    }
    if (volume > 128) {
        volume = 128;
    }
    opt_music_volume = volume;
    return true;
}

// --- sound effects ---

int hw_audio_sfx_batch_start(int sfx_index_max) {
    (void)sfx_index_max;
    return 0;
}

int hw_audio_sfx_batch_end(void) {
    return 0;
}

int hw_audio_sfx_init(int sfx_index, const uint8_t* data_in, uint32_t len_in) {
    if (!audio_started || !opt_sfx_enabled) {
        return 0;
    }
    if (sfx_index >= sfx_num) {
        const int n   = sfx_index + 1;
        sfx_t*    tbl = realloc(sfxtbl, (size_t)n * sizeof(sfx_t));
        if (tbl == NULL) {
            return -1;
        }
        memset(&tbl[sfx_num], 0, (size_t)(n - sfx_num) * sizeof(sfx_t));
        sfxtbl  = tbl;
        sfx_num = n;
    }
    if (sfxtbl[sfx_index].data != NULL) {
        hw_audio_sfx_release(sfx_index);
    }
    uint8_t* data = NULL;
    uint32_t len  = 0;
    if (!fmt_sfx_convert(data_in, len_in, &data, &len, NULL, SFX_RATE, false)) {
        log_warning("sfx %i: the conversion failed\n", sfx_index);
        return -1;
    }
    sfxtbl[sfx_index].data   = (int16_t*)data;
    sfxtbl[sfx_index].frames = len / 4;
    return 0;
}

void hw_audio_sfx_release(int sfx_index) {
    if (sfx_index < 0 || sfx_index >= sfx_num || sfxtbl[sfx_index].data == NULL) {
        return;
    }
    portENTER_CRITICAL(&voice_lock);
    const bool playing = voice.index == sfx_index;
    portEXIT_CRITICAL(&voice_lock);
    if (playing) {
        hw_audio_sfx_stop();
        // The audio task may be inside a block of this effect.
        vTaskDelay(pdMS_TO_TICKS(30));
    }
    lib_free(sfxtbl[sfx_index].data);
    sfxtbl[sfx_index].data   = NULL;
    sfxtbl[sfx_index].frames = 0;
}

void hw_audio_sfx_play(int sfx_index) {
    if (audio_started && opt_sfx_enabled && sfx_index >= 0 && sfx_index < sfx_num &&
        sfxtbl[sfx_index].data != NULL) {
        voice_set(sfx_index, sfxtbl[sfx_index].data, sfxtbl[sfx_index].frames);
    }
}

void hw_audio_sfx_stop(void) {
    voice_set(-1, NULL, 0);
}

bool hw_audio_sfx_volume(int volume) {
    if (volume < 0) {
        volume = 0;
    }
    if (volume > 128) {
        volume = 128;
    }
    sfx_volume     = volume;
    opt_sfx_volume = volume;
    return true;
}
