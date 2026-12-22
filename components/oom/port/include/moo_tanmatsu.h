// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-only
//
// Master of Orion (1oom) on the Tanmatsu: the game task, the way back to the
// launcher and the paths on the SD card.

#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MOO_SD_MOUNT "/sd"
// The folder with Master of Orion's LBX files. The user sees it as /moo.
#define MOO_FOLDER   "/moo"
#define MOO_GAME_DIR MOO_SD_MOUNT MOO_FOLDER
// The port's own files and 1oom's: the log, the configuration, the saved
// games. Not in /sd/apps/<slug>, which the launcher replaces on an update.
#define MOO_USER_DIR MOO_SD_MOUNT "/1oom"

typedef void (*moo_fatal_fn)(const char* message);

// Starts the game in its own task. Returns at once. fatal shows a message,
// waits for a key and goes to the launcher: for a game that stops with an
// error.
void moo_tanmatsu_start(moo_fatal_fn fatal);

// The power button: asks the game to quit at its next look at the events. A
// second call, or a game that does not look in time, goes to the launcher.
void moo_tanmatsu_leave(void);

// True once the power button asked the game to quit.
bool moo_tanmatsu_leaving(void);

// Stops sound, display and USB, flushes the log and goes to the launcher.
void moo_tanmatsu_quit(void) __attribute__((noreturn));

#ifdef __cplusplus
}
#endif
