// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-only
//
// 1oom's os/ layer (src/os.h) for the Tanmatsu, in the place of
// src/os/unix/os.c: the game data is in /moo on the SD card, and what 1oom
// writes (configuration, saved games, its log) goes to /1oom.

#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "lib.h"
#include "moo_tanmatsu.h"
#include "options.h"
#include "os.h"
#include "types.h"
#include "util.h"

const struct cmdline_options_s os_cmdline_options[] = {{NULL, 0, NULL, NULL, NULL, NULL}};

const char* idstr_os = "tanmatsu";

static char* data_path = NULL;
static char* user_path = NULL;
// The -data path, the card's folder, and the end mark.
static const char* all_data_paths[3];

int os_early_init(void) {
    return 0;
}

int os_init(void) {
    return 0;
}

void os_shutdown(void) {
    lib_free(user_path);
    user_path = NULL;
    lib_free(data_path);
    data_path = NULL;
}

const char** os_get_paths_data(void) {
    int i = 0;
    if (data_path != NULL) {
        all_data_paths[i++] = data_path;
    }
    all_data_paths[i++] = MOO_GAME_DIR;
    all_data_paths[i]   = NULL;
    return all_data_paths;
}

const char* os_get_path_data(void) {
    return data_path;
}

void os_set_path_data(const char* path) {
    char* old = data_path;
    data_path = lib_stralloc(path);
    lib_free(old);
}

const char* os_get_path_user(void) {
    if (user_path == NULL) {
        user_path = lib_stralloc(MOO_USER_DIR);
    }
    return user_path;
}

void os_set_path_user(const char* path) {
    char* old = user_path;
    user_path = lib_stralloc(path);
    lib_free(old);
}

int os_make_path(const char* path) {
    if ((path == NULL) || ((path[0] == '.') && (path[1] == '\0'))) {
        return 0;
    }
    struct stat st;
    if (stat(path, &st) != 0) {
        return mkdir(path, 0777);
    }
    return 0;
}

int os_make_path_user(void) {
    return os_make_path(os_get_path_user());
}

int os_make_path_for(const char* filename) {
    int   res = 0;
    char* path;
    util_fname_split(filename, &path, NULL);
    if (path != NULL) {
        res = os_make_path(path);
        lib_free(path);
    }
    return res;
}

// NULL: 1oom's own names (1oomsave_N.bin, 1oom_config_....txt).
const char* os_get_fname_save_slot(char* buf, size_t bufsize, int savei) {
    (void)buf;
    (void)bufsize;
    (void)savei;
    return NULL;
}

const char* os_get_fname_save_year(char* buf, size_t bufsize, int year) {
    (void)buf;
    (void)bufsize;
    (void)year;
    return NULL;
}

const char* os_get_fname_cfg(char* buf, size_t bufsize, const char* gamestr, const char* uistr, const char* hwstr) {
    (void)buf;
    (void)bufsize;
    (void)gamestr;
    (void)uistr;
    (void)hwstr;
    return NULL;
}

const char* os_get_fname_log(char* buf, size_t bufsize) {
    if (buf) {
        lib_strcpy(buf, "1oom_log.txt", bufsize);
        return buf;
    }
    return "1oom_log.txt";
}
