// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-only
//
// The parts of the Tanmatsu hardware layer for 1oom (src/hw.h), to each
// other.

#pragma once

#include <stdbool.h>
#include <stdint.h>

// hw_input.c
void hw_input_start(void);
void hw_input_stop(void);
void hw_input_pump(void);   // on the game task, from hw_event_handle()
void hw_input_set_mouse_limits(int w, int h);

// hw_video.c
void     hw_video_shutdown(void);
void     hw_video_toggle_wide(void);   // 4:3 or the panel's width
uint32_t hw_video_take_frames(void);  // pictures made since the last call

// hw_audio.c
int  hw_audio_init(void);
void hw_audio_shutdown(void);
