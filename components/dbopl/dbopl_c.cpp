// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// See include/dbopl_c.h. The chip state is read for every sample, so it lives
// in internal RAM on the badge (falling back to PSRAM); the emulator's code
// runs from IRAM (linker.lf).

#include "dbopl_c.h"

#include <new>
#include <stdlib.h>

#include "dosbox/dbopl.h"

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
static void* chip_alloc(size_t size) {
    void* p = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    return p != NULL ? p : heap_caps_malloc(size, MALLOC_CAP_SPIRAM);
}
#else
static void* chip_alloc(size_t size) {
    return malloc(size);
}
#endif

struct dbopl {
    DBOPL::Handler handler;
};

extern "C" dbopl_t* dbopl_new(unsigned rate) {
    void* mem = chip_alloc(sizeof(dbopl));
    if (mem == NULL) {
        return NULL;
    }
    dbopl* chip = new (mem) dbopl;
    chip->handler.Init(rate);
    return chip;
}

extern "C" void dbopl_free(dbopl_t* chip) {
    if (chip != NULL) {
        chip->~dbopl();
        free(chip);
    }
}

extern "C" void dbopl_write(dbopl_t* chip, unsigned reg, unsigned val) {
    chip->handler.WriteReg(reg, (Bit8u)val);
}

extern "C" void dbopl_generate(dbopl_t* chip, int16_t* out, unsigned frames) {
    Bit32s buf[512 * 2];
    while (frames > 0) {
        Bitu n = frames > 512 ? 512 : frames;
        chip->handler.GenerateArr(buf, &n);  // n comes back as what it made
        for (Bitu i = 0; i < n * 2; i++) {
            const Bit32s s = buf[i];
            out[i]         = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
        }
        out    += n * 2;
        frames -= (unsigned)n;
    }
}
