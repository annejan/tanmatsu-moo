# Master of Orion (1oom) on the Tanmatsu: notes

## The human's answers

- 2026-12-23: a native port, not DOSBox ("native"), on 1oom.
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
  stereo, one voice, as upstream's SDL layer. No music yet.
- Tasks: game on core 0, 256 KB stack in PSRAM, priority 5. Input drain task
  on core 1. Engine `.bss` in PSRAM (`linker.lf`), port files internal.
- Input: arrows are the game's own (pointer jumps between buttons);
  Fn + arrows move the pointer freely; left and right space bars are the
  mouse buttons, the middle one is space; Fn + F1..F6 is F7..F12; USB mouse.
- exit(): wrapped, runs the engine's atexit function (writes the
  configuration), then the launcher. Power button: the game task calls
  exit() at its next event poll; after 5 s, or at a second press, a hard quit.

## Open

- Music: XMIDI for OPL. Needs a synthesizer that fits GPL-2.0-only: an OPL
  emulator under GPL-2+ or LGPL-2.1+ (Nuked OPL3, DOSBox dbopl) with a small
  AIL driver that reads the game's own FAT.OPL timbres, or a GM synthesizer
  under MIT (TinySoundFont) with a sound font on the card.

## The badge protocol

- Claim with `badge_claim` (sd_folders: /sd/moo, /sd/1oom), install with
  `appfs_install`, release after.

## Builds

| Build | What changed | Result |
|---|---|---|
| 1 | First link: debug 0x11f810 bytes, release 0xf7420 | not yet on the badge |

## Lessons for the skill

- 1oom's `menu_make_enum()` calls pass `int*` for `int32_t*`: an error from GCC 14 on riscv32 (`int32_t` is `long`). `-Wno-incompatible-pointer-types` for the engine. Source: components/oom/CMakeLists.txt. Badge: no. Belongs: scaffold/toolchain.md.
- An include directory in the build folder given to `idf_component_register(PRIV_INCLUDE_DIRS)` must exist at configure time: add it with `target_include_directories()` after `file(MAKE_DIRECTORY)`. Source: components/oom/CMakeLists.txt. Badge: no. Belongs: scaffold/toolchain.md.
