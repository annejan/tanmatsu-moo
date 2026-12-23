// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A C interface to one DOSBox OPL2/OPL3 emulator chip (dosbox/dbopl.cpp, as
// libADLMIDI ships it). The chip runs at the rate given to dbopl_new(), so a
// 22050 Hz chip costs about half of a 44100 Hz one.

#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct dbopl dbopl_t;

/// A new chip at `rate` Hz, in internal RAM on the badge. NULL without memory.
dbopl_t* dbopl_new(unsigned rate);
void     dbopl_free(dbopl_t* chip);

/// Write `val` to register `reg` (0x000-0x1ff; 0x100 and up is the OPL3's
/// second bank). Takes effect at the next generated sample.
void dbopl_write(dbopl_t* chip, unsigned reg, unsigned val);

/// Generate `frames` interleaved stereo frames, clamped to 16 bits.
void dbopl_generate(dbopl_t* chip, int16_t* out, unsigned frames);

#ifdef __cplusplus
}
#endif
