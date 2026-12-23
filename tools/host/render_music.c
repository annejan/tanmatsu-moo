// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-only
//
// PC test of the music (components/oom/port/moo_music.c): renders one tune
// of MUSIC.LBX to a WAV file, with the timbres of FAT.OPL, through the same
// code as on the badge. tools/host/build.sh builds it.
//
//   render_music <folder with MUSIC.LBX and FAT.OPL> <tune> <seconds> <out.wav>
//   render_music <folder> all 0 -        the peak and length of every tune

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fmt_mus.h"
#include "moo_music.h"

#define RATE 44100

// What fmt_mus.c needs of 1oom's lib.c and log.c.
void* lib_malloc(size_t size) {
    return calloc(1, size);
}
void* lib_realloc(void* ptr, size_t size) {
    return realloc(ptr, size);
}
void lib_free(void* ptr) {
    free(ptr);
}
void log_message(const char* format, ...) {
    (void)format;
}
void log_warning(const char* format, ...) {
    va_list ap;
    va_start(ap, format);
    vfprintf(stderr, format, ap);
    va_end(ap);
}
void log_error(const char* format, ...) {
    va_list ap;
    va_start(ap, format);
    vfprintf(stderr, format, ap);
    va_end(ap);
}

static uint8_t* load(const char* dir, const char* name, uint32_t* len) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE* f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(stderr, "cannot open %s\n", path);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    *len = (uint32_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t* data = malloc(*len);
    if (fread(data, 1, *len, f) != *len) {
        exit(1);
    }
    fclose(f);
    return data;
}

static uint32_t le32(const uint8_t* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put32(FILE* f, uint32_t v) {
    fputc(v & 0xff, f);
    fputc(v >> 8 & 0xff, f);
    fputc(v >> 16 & 0xff, f);
    fputc(v >> 24 & 0xff, f);
}

// Renders tune `index`. seconds 0: to its end, at most 10 minutes (a tune
// that loops: one minute). Returns the peak.
static int render(const uint8_t* lbx, int index, int seconds, const char* out) {
    const uint32_t start = le32(&lbx[8 + index * 4]), end = le32(&lbx[8 + (index + 1) * 4]);
    uint8_t*       smf     = NULL;
    uint32_t       smf_len = 0;
    bool           loops   = false;
    if (!fmt_mus_convert_xmid(&lbx[start], end - start, &smf, &smf_len, &loops)) {
        fprintf(stderr, "tune %d: not converted\n", index);
        return -1;
    }
    FILE* f = NULL;
    if (out != NULL && strcmp(out, "-") != 0) {
        f = fopen(out, "wb");
        fwrite("RIFF", 1, 4, f);
        put32(f, 0);
        fwrite("WAVEfmt ", 1, 8, f);
        put32(f, 16);
        put32(f, 0x00020001);
        put32(f, RATE);
        put32(f, RATE * 4);
        put32(f, 0x00100004);
        fwrite("data", 1, 4, f);
        put32(f, 0);
    }
    moo_music_start(smf, smf_len, loops);
    const long limit = seconds > 0 ? (long)seconds * RATE : (loops ? 60L : 600L) * RATE;
    long       total = 0, nonzero = 0;
    int        peak  = 0;
    static int16_t block[512 * 2];
    while (total < limit && (seconds > 0 || moo_music_playing() != NULL)) {
        memset(block, 0, sizeof(block));
        moo_music_render(block, 512, 128);
        for (int i = 0; i < 1024; i++) {
            const int a = abs(block[i]);
            if (a > peak) {
                peak = a;
            }
            nonzero += a > 64;
        }
        if (f != NULL) {
            fwrite(block, 1, sizeof(block), f);
        }
        total += 512;
    }
    moo_music_stop();
    if (f != NULL) {
        fseek(f, 4, SEEK_SET);
        put32(f, (uint32_t)(36 + total * 4));
        fseek(f, 40, SEEK_SET);
        put32(f, (uint32_t)(total * 4));
        fclose(f);
    }
    printf("tune %2d: %6u bytes of MIDI, %s, %5.1f s, peak %5d, %3ld%% not silent\n", index, smf_len,
           loops ? "loops" : "once ", (double)total / RATE, peak, total ? nonzero * 50 / total : 0);
    free(smf);
    return peak;
}

int main(int argc, char** argv) {
    if (argc < 5) {
        fprintf(stderr, "usage: %s <folder> <tune|all> <seconds> <out.wav|->\n", argv[0]);
        return 1;
    }
    uint32_t lbx_len, bank_len;
    uint8_t* lbx  = load(argv[1], "MUSIC.LBX", &lbx_len);
    uint8_t* bank = load(argv[1], "FAT.OPL", &bank_len);
    if (!moo_music_init(RATE, bank, bank_len)) {
        fprintf(stderr, "the music did not start\n");
        return 1;
    }
    const int count = lbx[0] | lbx[1] << 8;
    if (strcmp(argv[2], "all") == 0) {
        int bad = 0;
        for (int i = 0; i < count; i++) {
            bad += render(lbx, i, atoi(argv[3]), NULL) <= 0;
        }
        return bad != 0;
    }
    return render(lbx, atoi(argv[2]), atoi(argv[3]), argv[4]) <= 0;
}
