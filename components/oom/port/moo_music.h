// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-only
//
// The music of Master of Orion: a player for the MIDI files that 1oom makes
// from the game's XMIDI tunes, on an emulated OPL3 with the game's own
// timbres (FAT.OPL). No operating system calls: it also builds on a PC
// (tools/host/).
//
// Not thread safe. On the badge every call but moo_music_init() comes from
// the audio task (port/hw_audio.c).

#pragma once

#include <stdbool.h>
#include <stdint.h>

// rate: of the output, in Hz. bank: the contents of FAT.OPL (an AIL global
// timbre library), which must stay valid. False without memory or with a
// bank that cannot be read.
bool moo_music_init(unsigned rate, const uint8_t* bank, uint32_t bank_len);

// Starts a tune: a format 0 MIDI file, which must stay valid while it plays.
void moo_music_start(const uint8_t* smf, uint32_t len, bool loops);
// Stops at once.
void moo_music_stop(void);
// Stops after a fade of about a second.
void moo_music_fadeout(void);
// The tune that plays (its smf pointer), or NULL.
const uint8_t* moo_music_playing(void);

// Adds `frames` stereo frames of music to `out`, at `volume` (0..128).
void moo_music_render(int16_t* out, int frames, int volume);
