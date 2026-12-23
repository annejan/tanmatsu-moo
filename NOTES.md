# Master of Orion (1oom) on the Tanmatsu: notes

## The human's answers

- 2026-12-23: a native port, not DOSBox ("native"), on 1oom.
- 2026-12-23: the card was in a reader; the 35 LBX files went to `/moo`
  on it (FAT.OPL not yet: upload it over badgelink).
- Game data: the human's GOG copy, `~/Downloads/gog_master_of_orion_2.0.0.2.sh`
  (a zip after a shell header; the LBX files are in `data/noarch/data/`).
  Never in the repository.

## Decisions

- Engine: 1oom-fork/1oom, pinned as a submodule at `components/oom/1oom`
  (v1.11.9-7-g2ed6f4a9), unchanged. GPL-2.0-only: the port's files are
  GPL-2.0-only too. No GPL-3 code may be linked (so no libADLMIDI).
- Scaffold: tanmatsu-port-kit `examples/minimal` and tanmatsu-dethrace
  (Makefile, main.c shape, game task, input drain task). Port kit pinned as a
  submodule at `port-kit` (2dd8dd4).
- Platform layer: 1oom's own `src/hw.h` and `src/os.h`, written new in
  `components/oom/port/` in the place of `src/hw/sdl` and `src/os/unix`.
- Data folder on the card: `/moo` (the LBX files). 1oom's own files
  (configuration, saved games) and the log: `/1oom`.
- Video: 320x200 8-bit through a 256-entry RGB565 table on the CPU into three
  pictures, `tpk_display` with pixel aspect 1.2. A palette change presents
  the last picture again (fades).
- Audio: `tpk_audio` at 44100 Hz. Effects converted by 1oom to 22050 Hz
  stereo, one voice, as upstream's SDL layer. Music: see below.
- Tasks: game on core 0, 256 KB stack in PSRAM, priority 5. Input drain task
  on core 1. Engine `.bss` in PSRAM (`linker.lf`), port files internal.
- Input: arrows are the game's own (pointer jumps between buttons);
  Fn + arrows move the pointer freely; left and right space bars are the
  mouse buttons, the middle one is space; Fn + F1..F6 is F7..F12; USB mouse.
- exit(): wrapped, runs the engine's atexit function (writes the
  configuration), then the launcher. Power button: the game task calls
  exit() at its next event poll; after 5 s, or at a second press, a hard quit.

## Music

- `components/dbopl`: copied from tanmatsu-doom (3b0a329), DOSBox's OPL3
  (GPL-2.0-or-later), proven there on the badge at 44100 Hz.
- `port/moo_music.c`: a player for the MIDI that 1oom's `fmt_mus.c` makes
  from XMIDI, with the timbres of `FAT.OPL` (bank 55 melodic, bank 127
  drums with the note in the transpose byte, all two-operator). AIL 2 rules:
  velocity table, level on the carrier (and modulator when additive), pitch
  bend range 12, controller 114 is the bank. 18 OPL3 voices.
- Runs on the audio task; the game task gives one order at a time
  (`hw_audio.c`).
- PC test: `tools/host/build.sh`, then
  `build/host/render_music <data folder> all 0 -`: all 40 tunes render,
  peak at most 18138 of 32767 at full volume. Not yet heard by the human.
- `FAT.OPL` must be in `/moo` next to the LBX files.

## The badge protocol

- Claim with `badge_claim` (sd_folders: /sd/moo, /sd/1oom), install with
  `appfs_install`, release after.

## Builds

| Build | What changed | Result |
|---|---|---|
| 1 | First link: debug 0x11f810 bytes, release 0xf7420 | not yet on the badge |
| 2 | Music: dbopl and moo_music.c. Debug 0x129700, release 0x101260 | not yet on the badge |

## Lessons for the skill

- 1oom's `menu_make_enum()` calls pass `int*` for `int32_t*`: an error from GCC 14 on riscv32 (`int32_t` is `long`). `-Wno-incompatible-pointer-types` for the engine. Source: components/oom/CMakeLists.txt. Badge: no. Belongs: scaffold/toolchain.md.
- An include directory in the build folder given to `idf_component_register(PRIV_INCLUDE_DIRS)` must exist at configure time: add it with `target_include_directories()` after `file(MAKE_DIRECTORY)`. Source: components/oom/CMakeLists.txt. Badge: no. Belongs: scaffold/toolchain.md.
