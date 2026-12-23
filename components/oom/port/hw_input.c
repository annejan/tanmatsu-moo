// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-only
//
// Keys and the mouse for 1oom (src/kbd.h, src/mouse.h), from the badge's
// keyboard, a USB keyboard and a USB mouse.
//
// Master of Orion is played with a mouse. Without one:
//   arrow keys            the game's own: the pointer jumps to the next
//                         button or star in that direction
//   Fn + arrow keys       move the pointer freely, faster the longer held
//   left space bar        left mouse button
//   right space bar       right mouse button
//   middle space bar      space
//   Fn + F1 to F6         F7 to F12
//   Fn + Backspace        Delete
//   Fn + W                the picture wide (the panel's width) or 4:3
//   volume keys           speaker volume
//   power button          leave the game (moo_tanmatsu_leave())
// A USB mouse moves the same pointer.
//
// The BSP reports PC set 1 scancodes, with 0xe0 in a second byte for the
// grey keys. A task takes the events from the BSP's small queue at once; the
// game task turns them into 1oom's key presses in hw_input_pump().

#include <stdatomic.h>
#include <stdbool.h>
#include <string.h>

#include "badge_hid_host.h"
#include "bsp/input.h"
#include "bsp/power.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "hw.h"
#include "hw_port.h"
#include "kbd.h"
#include "moo_tanmatsu.h"
#include "mouse.h"
#include "tpk_audio.h"

static const char TAG[] = "moo-input";

// --- scancode to 1oom key ---

typedef struct {
    uint8_t key;     // mookey_t
    char    plain;   // the character without Shift, or 0
    char    shifted; // the character with Shift, or 0
} key_def_t;

#define K(code, key, plain, shifted) [code] = {key, plain, shifted}

static const key_def_t keys[0x60] = {
    K(BSP_INPUT_SCANCODE_ESC, MOO_KEY_ESCAPE, 0, 0),
    K(BSP_INPUT_SCANCODE_1, MOO_KEY_1, '1', '!'),
    K(BSP_INPUT_SCANCODE_2, MOO_KEY_2, '2', '@'),
    K(BSP_INPUT_SCANCODE_3, MOO_KEY_3, '3', '#'),
    K(BSP_INPUT_SCANCODE_4, MOO_KEY_4, '4', '$'),
    K(BSP_INPUT_SCANCODE_5, MOO_KEY_5, '5', '%'),
    K(BSP_INPUT_SCANCODE_6, MOO_KEY_6, '6', '^'),
    K(BSP_INPUT_SCANCODE_7, MOO_KEY_7, '7', '&'),
    K(BSP_INPUT_SCANCODE_8, MOO_KEY_8, '8', '*'),
    K(BSP_INPUT_SCANCODE_9, MOO_KEY_9, '9', '('),
    K(BSP_INPUT_SCANCODE_0, MOO_KEY_0, '0', ')'),
    K(BSP_INPUT_SCANCODE_MINUS, MOO_KEY_MINUS, '-', '_'),
    K(BSP_INPUT_SCANCODE_EQUAL, MOO_KEY_EQUALS, '=', '+'),
    K(BSP_INPUT_SCANCODE_BACKSPACE, MOO_KEY_BACKSPACE, 0, 0),
    K(BSP_INPUT_SCANCODE_TAB, MOO_KEY_TAB, 0, 0),
    K(BSP_INPUT_SCANCODE_Q, MOO_KEY_q, 'q', 'Q'),
    K(BSP_INPUT_SCANCODE_W, MOO_KEY_w, 'w', 'W'),
    K(BSP_INPUT_SCANCODE_E, MOO_KEY_e, 'e', 'E'),
    K(BSP_INPUT_SCANCODE_R, MOO_KEY_r, 'r', 'R'),
    K(BSP_INPUT_SCANCODE_T, MOO_KEY_t, 't', 'T'),
    K(BSP_INPUT_SCANCODE_Y, MOO_KEY_y, 'y', 'Y'),
    K(BSP_INPUT_SCANCODE_U, MOO_KEY_u, 'u', 'U'),
    K(BSP_INPUT_SCANCODE_I, MOO_KEY_i, 'i', 'I'),
    K(BSP_INPUT_SCANCODE_O, MOO_KEY_o, 'o', 'O'),
    K(BSP_INPUT_SCANCODE_P, MOO_KEY_p, 'p', 'P'),
    K(BSP_INPUT_SCANCODE_LEFTBRACE, MOO_KEY_LEFTBRACKET, '[', '{'),
    K(BSP_INPUT_SCANCODE_RIGHTBRACE, MOO_KEY_RIGHTBRACKET, ']', '}'),
    K(BSP_INPUT_SCANCODE_ENTER, MOO_KEY_RETURN, 0, 0),
    K(BSP_INPUT_SCANCODE_LEFTCTRL, MOO_KEY_LCTRL, 0, 0),
    K(BSP_INPUT_SCANCODE_A, MOO_KEY_a, 'a', 'A'),
    K(BSP_INPUT_SCANCODE_S, MOO_KEY_s, 's', 'S'),
    K(BSP_INPUT_SCANCODE_D, MOO_KEY_d, 'd', 'D'),
    K(BSP_INPUT_SCANCODE_F, MOO_KEY_f, 'f', 'F'),
    K(BSP_INPUT_SCANCODE_G, MOO_KEY_g, 'g', 'G'),
    K(BSP_INPUT_SCANCODE_H, MOO_KEY_h, 'h', 'H'),
    K(BSP_INPUT_SCANCODE_J, MOO_KEY_j, 'j', 'J'),
    K(BSP_INPUT_SCANCODE_K, MOO_KEY_k, 'k', 'K'),
    K(BSP_INPUT_SCANCODE_L, MOO_KEY_l, 'l', 'L'),
    K(BSP_INPUT_SCANCODE_SEMICOLON, MOO_KEY_SEMICOLON, ';', ':'),
    K(BSP_INPUT_SCANCODE_APOSTROPHE, MOO_KEY_QUOTE, '\'', '"'),
    K(BSP_INPUT_SCANCODE_GRAVE, MOO_KEY_BACKQUOTE, '`', '~'),
    K(BSP_INPUT_SCANCODE_LEFTSHIFT, MOO_KEY_LSHIFT, 0, 0),
    K(BSP_INPUT_SCANCODE_BACKSLASH, MOO_KEY_BACKSLASH, '\\', '|'),
    K(BSP_INPUT_SCANCODE_Z, MOO_KEY_z, 'z', 'Z'),
    K(BSP_INPUT_SCANCODE_X, MOO_KEY_x, 'x', 'X'),
    K(BSP_INPUT_SCANCODE_C, MOO_KEY_c, 'c', 'C'),
    K(BSP_INPUT_SCANCODE_V, MOO_KEY_v, 'v', 'V'),
    K(BSP_INPUT_SCANCODE_B, MOO_KEY_b, 'b', 'B'),
    K(BSP_INPUT_SCANCODE_N, MOO_KEY_n, 'n', 'N'),
    K(BSP_INPUT_SCANCODE_M, MOO_KEY_m, 'm', 'M'),
    K(BSP_INPUT_SCANCODE_COMMA, MOO_KEY_COMMA, ',', '<'),
    K(BSP_INPUT_SCANCODE_DOT, MOO_KEY_PERIOD, '.', '>'),
    K(BSP_INPUT_SCANCODE_SLASH, MOO_KEY_SLASH, '/', '?'),
    K(BSP_INPUT_SCANCODE_RIGHTSHIFT, MOO_KEY_RSHIFT, 0, 0),
    K(BSP_INPUT_SCANCODE_KPASTERISK, MOO_KEY_KP_MULTIPLY, '*', '*'),
    K(BSP_INPUT_SCANCODE_LEFTALT, MOO_KEY_LALT, 0, 0),
    K(BSP_INPUT_SCANCODE_SPACE, MOO_KEY_SPACE, ' ', ' '),
    K(BSP_INPUT_SCANCODE_CAPSLOCK, MOO_KEY_CAPSLOCK, 0, 0),
    K(BSP_INPUT_SCANCODE_F1, MOO_KEY_F1, 0, 0),
    K(BSP_INPUT_SCANCODE_F2, MOO_KEY_F2, 0, 0),
    K(BSP_INPUT_SCANCODE_F3, MOO_KEY_F3, 0, 0),
    K(BSP_INPUT_SCANCODE_F4, MOO_KEY_F4, 0, 0),
    K(BSP_INPUT_SCANCODE_F5, MOO_KEY_F5, 0, 0),
    K(BSP_INPUT_SCANCODE_F6, MOO_KEY_F6, 0, 0),
    K(BSP_INPUT_SCANCODE_F7, MOO_KEY_F7, 0, 0),
    K(BSP_INPUT_SCANCODE_F8, MOO_KEY_F8, 0, 0),
    K(BSP_INPUT_SCANCODE_F9, MOO_KEY_F9, 0, 0),
    K(BSP_INPUT_SCANCODE_F10, MOO_KEY_F10, 0, 0),
    K(BSP_INPUT_SCANCODE_KP7, MOO_KEY_KP7, 0, 0),
    K(BSP_INPUT_SCANCODE_KP8, MOO_KEY_KP8, 0, 0),
    K(BSP_INPUT_SCANCODE_KP9, MOO_KEY_KP9, 0, 0),
    K(BSP_INPUT_SCANCODE_KPMINUS, MOO_KEY_KP_MINUS, '-', '-'),
    K(BSP_INPUT_SCANCODE_KP4, MOO_KEY_KP4, 0, 0),
    K(BSP_INPUT_SCANCODE_KP5, MOO_KEY_KP5, 0, 0),
    K(BSP_INPUT_SCANCODE_KP6, MOO_KEY_KP6, 0, 0),
    K(BSP_INPUT_SCANCODE_KPPLUS, MOO_KEY_KP_PLUS, '+', '+'),
    K(BSP_INPUT_SCANCODE_KP1, MOO_KEY_KP1, 0, 0),
    K(BSP_INPUT_SCANCODE_KP2, MOO_KEY_KP2, 0, 0),
    K(BSP_INPUT_SCANCODE_KP3, MOO_KEY_KP3, 0, 0),
    K(BSP_INPUT_SCANCODE_KP0, MOO_KEY_KP0, 0, 0),
    K(BSP_INPUT_SCANCODE_KPDOT, MOO_KEY_KP_PERIOD, '.', '.'),
    K(BSP_INPUT_SCANCODE_F11, MOO_KEY_F11, 0, 0),
    K(BSP_INPUT_SCANCODE_F12, MOO_KEY_F12, 0, 0),
};

static key_def_t key_of(uint32_t code) {
    static const key_def_t none = {MOO_KEY_UNKNOWN, 0, 0};
    switch (code) {
        case BSP_INPUT_SCANCODE_ESCAPED_KPENTER:
            return (key_def_t){MOO_KEY_RETURN, 0, 0};
        case BSP_INPUT_SCANCODE_ESCAPED_RCTRL:
            return (key_def_t){MOO_KEY_RCTRL, 0, 0};
        case BSP_INPUT_SCANCODE_ESCAPED_RALT:
            return (key_def_t){MOO_KEY_RALT, 0, 0};
        case BSP_INPUT_SCANCODE_ESCAPED_GREY_HOME:
            return (key_def_t){MOO_KEY_HOME, 0, 0};
        case BSP_INPUT_SCANCODE_ESCAPED_GREY_UP:
            return (key_def_t){MOO_KEY_UP, 0, 0};
        case BSP_INPUT_SCANCODE_ESCAPED_GREY_PGUP:
            return (key_def_t){MOO_KEY_PAGEUP, 0, 0};
        case BSP_INPUT_SCANCODE_ESCAPED_GREY_KPSLASH:
            return (key_def_t){MOO_KEY_KP_DIVIDE, '/', '/'};
        case BSP_INPUT_SCANCODE_ESCAPED_GREY_LEFT:
            return (key_def_t){MOO_KEY_LEFT, 0, 0};
        case BSP_INPUT_SCANCODE_ESCAPED_GREY_RIGHT:
            return (key_def_t){MOO_KEY_RIGHT, 0, 0};
        case BSP_INPUT_SCANCODE_ESCAPED_GREY_END:
            return (key_def_t){MOO_KEY_END, 0, 0};
        case BSP_INPUT_SCANCODE_ESCAPED_GREY_DOWN:
            return (key_def_t){MOO_KEY_DOWN, 0, 0};
        case BSP_INPUT_SCANCODE_ESCAPED_GREY_PGDN:
            return (key_def_t){MOO_KEY_PAGEDOWN, 0, 0};
        case BSP_INPUT_SCANCODE_ESCAPED_GREY_INSERT:
            return (key_def_t){MOO_KEY_INSERT, 0, 0};
        case BSP_INPUT_SCANCODE_ESCAPED_GREY_DEL:
            return (key_def_t){MOO_KEY_DELETE, 0, 0};
        default:
            break;
    }
    if (code < sizeof(keys) / sizeof(keys[0])) {
        return keys[code];
    }
    return none;
}

// --- state, all on the game task ---

static bool     text_input;
static bool     repeat_enabled = true;
static bool     fn_held;
static uint32_t mods;  // MOO_MOD_*

// What each key sent when it went down, so that it releases the same thing
// whatever Fn does in the meantime. Index: the scancode, grey keys at 0x80.
enum {
    SENT_NONE = 0,
    SENT_KEY,      // a key of the game
    SENT_POINTER,  // Fn + arrow: the pointer
};
static struct {
    uint8_t what;
    uint8_t key;
} sent[256];

// The key that repeats.
#define REPEAT_DELAY_US 400000
#define REPEAT_RATE_US  50000
static struct {
    uint8_t  index;  // in sent[], 0: none
    uint8_t  key;
    char     ch, shifted;
    int64_t  next_us;
} repeat;

// The pointer, moved by Fn + arrows and by a USB mouse.
static int     mouse_w = 320, mouse_h = 200;
static uint8_t pointer_dirs;       // bit 0 left, 1 right, 2 up, 3 down
static int64_t pointer_since_us;   // when the first direction went down
static int64_t pointer_last_us;
static float   pointer_fx, pointer_fy;
static uint8_t badge_spaces;       // bit 0 left, 1 middle, 2 right
static bool    usb_space_down;
static int     key_buttons;        // MOUSE_BUTTON_MASK_* from the space bars
static int     usb_buttons;
static int     buttons_sent;
static bool    usb_seen;
static int     usb_last_x, usb_last_y, usb_last_scroll;
static int     usb_acc_x, usb_acc_y;
// A USB mouse counts about 3 for a pixel of the panel; the picture is 320
// wide on 768 of them.
#define USB_MOUSE_DIV 3

void hw_input_set_mouse_limits(int w, int h) {
    mouse_w = w;
    mouse_h = h;
}

static void pointer_move(int dx, int dy) {
    if (dx == 0 && dy == 0) {
        return;
    }
    int x = moouse_x + dx;
    int y = moouse_y + dy;
    x     = x < 0 ? 0 : (x > mouse_w - 1 ? mouse_w - 1 : x);
    y     = y < 0 ? 0 : (y > mouse_h - 1 ? mouse_h - 1 : y);
    mouse_set_xy_from_hw(x, y);
}

static void buttons_update(void) {
    const int b = key_buttons | usb_buttons;
    if (b != buttons_sent) {
        // Only on a change: every call with a button down is a click.
        buttons_sent = b;
        mouse_set_buttons_from_hw(b);
    }
}

static uint32_t mod_of(uint8_t key) {
    switch (key) {
        case MOO_KEY_LSHIFT:
        case MOO_KEY_RSHIFT:
            return MOO_MOD_SHIFT;
        case MOO_KEY_LCTRL:
        case MOO_KEY_RCTRL:
            return MOO_MOD_CTRL;
        case MOO_KEY_LALT:
        case MOO_KEY_RALT:
            return MOO_MOD_ALT;
        default:
            return 0;
    }
}

// A key press for the game, as upstream's SDL 2 layer sends it: with text
// input on, a printable key is only its character.
static void press(uint8_t key, char plain, char shifted) {
    if (text_input && plain != 0) {
        kbd_add_keypress(MOO_KEY_UNKNOWN, 0, (mods & MOO_MOD_SHIFT) ? shifted : plain);
        return;
    }
    kbd_add_keypress((mookey_t)key, mods, plain);
}

static void game_key_down(uint8_t index, key_def_t def) {
    mods |= mod_of(def.key);
    press(def.key, def.plain, def.shifted);
    if (!(text_input && def.plain != 0)) {
        kbd_set_pressed((mookey_t)def.key, mods, true);
    }
    if (mod_of(def.key) == 0) {
        repeat.index   = index;
        repeat.key     = def.key;
        repeat.ch      = def.plain;
        repeat.shifted = def.shifted;
        repeat.next_us = esp_timer_get_time() + REPEAT_DELAY_US;
    }
}

static void game_key_up(uint8_t index, uint8_t key) {
    mods &= ~mod_of(key);
    kbd_set_pressed((mookey_t)key, mods, false);
    if (repeat.index == index) {
        repeat.index = 0;
    }
}

static uint8_t pointer_bit(uint8_t key) {
    switch (key) {
        case MOO_KEY_LEFT:
            return 1;
        case MOO_KEY_RIGHT:
            return 2;
        case MOO_KEY_UP:
            return 4;
        case MOO_KEY_DOWN:
            return 8;
        default:
            return 0;
    }
}

static void handle_scancode(uint32_t raw) {
    const bool     release = (raw & BSP_INPUT_SCANCODE_RELEASE_MODIFIER) != 0;
    const uint32_t code    = raw & ~(uint32_t)BSP_INPUT_SCANCODE_RELEASE_MODIFIER;
    if (code == BSP_INPUT_SCANCODE_FN) {
        fn_held = !release;
        return;
    }
    if (code == BSP_INPUT_SCANCODE_SPACE) {
        // The badge's three space bars come as navigation events first. A
        // USB keyboard sends only the scancode.
        if (!release && badge_spaces == 0 && !usb_space_down) {
            usb_space_down = true;
        } else if (release && usb_space_down) {
            usb_space_down = false;
        } else {
            return;
        }
    }
    uint8_t index;
    if (code >= 0xe000 && code <= 0xe07f) {
        index = (uint8_t)(0x80 | (code & 0x7f));
    } else if (code > 0 && code < 0x80) {
        index = (uint8_t)code;
    } else {
        return;
    }
    key_def_t def = key_of(code);
    if (def.key == MOO_KEY_UNKNOWN) {
        return;
    }
    if (release) {
        const uint8_t what = sent[index].what;
        const uint8_t key  = sent[index].key;
        sent[index].what   = SENT_NONE;
        if (what == SENT_KEY) {
            game_key_up(index, key);
        } else if (what == SENT_POINTER) {
            pointer_dirs &= (uint8_t)~pointer_bit(key);
        }
        return;
    }
    if (sent[index].what != SENT_NONE) {
        return;  // a repeat of the keyboard: this file makes its own
    }
    if (fn_held) {
        const uint8_t bit = pointer_bit(def.key);
        if (bit != 0) {
            if (pointer_dirs == 0) {
                pointer_since_us = esp_timer_get_time();
                pointer_last_us  = pointer_since_us;
                pointer_fx       = 0;
                pointer_fy       = 0;
                // One pixel at once: a tap moves one pixel.
                pointer_move((bit == 2) - (bit == 1), (bit == 8) - (bit == 4));
            }
            pointer_dirs      |= bit;
            sent[index].what   = SENT_POINTER;
            sent[index].key    = def.key;
            return;
        }
        if (def.key == MOO_KEY_w) {
            hw_video_toggle_wide();
            return;
        }
        if (def.key >= MOO_KEY_F1 && def.key <= MOO_KEY_F6) {
            def.key = (uint8_t)(def.key + 6);
        } else if (def.key == MOO_KEY_BACKSPACE) {
            def.key = MOO_KEY_DELETE;
        }
    }
    sent[index].what = SENT_KEY;
    sent[index].key  = def.key;
    game_key_down(index, def);
}

static void handle_navigation(const bsp_input_event_args_navigation_t* nav) {
    switch (nav->key) {
        case BSP_INPUT_NAVIGATION_KEY_SPACE_L:
        case BSP_INPUT_NAVIGATION_KEY_SPACE_R: {
            const bool    left = nav->key == BSP_INPUT_NAVIGATION_KEY_SPACE_L;
            const uint8_t bit  = left ? 1 : 4;
            const int     mask = left ? MOUSE_BUTTON_MASK_LEFT : MOUSE_BUTTON_MASK_RIGHT;
            if (nav->state) {
                badge_spaces |= bit;
                key_buttons  |= mask;
            } else {
                badge_spaces &= (uint8_t)~bit;
                key_buttons  &= ~mask;
            }
            buttons_update();
            break;
        }
        case BSP_INPUT_NAVIGATION_KEY_SPACE_M: {
            // The space key of the game. Index 0x7f: no scancode has it.
            const key_def_t space = {MOO_KEY_SPACE, ' ', ' '};
            if (nav->state && !(badge_spaces & 2)) {
                badge_spaces |= 2;
                sent[0x7f].what = SENT_KEY;
                sent[0x7f].key  = MOO_KEY_SPACE;
                game_key_down(0x7f, space);
            } else if (!nav->state && (badge_spaces & 2)) {
                badge_spaces &= (uint8_t)~2;
                sent[0x7f].what = SENT_NONE;
                game_key_up(0x7f, MOO_KEY_SPACE);
            }
            break;
        }
        case BSP_INPUT_NAVIGATION_KEY_VOLUME_UP:
        case BSP_INPUT_NAVIGATION_KEY_VOLUME_DOWN:
            if (nav->state) {
                const int step = nav->key == BSP_INPUT_NAVIGATION_KEY_VOLUME_UP ? 5 : -5;
                int       vol  = tpk_audio_get_volume() + step;
                tpk_audio_set_volume(vol < 0 ? 0 : (vol > 100 ? 100 : vol));
            }
            break;
        default:
            break;  // everything else also arrives as a scancode
    }
}

static void release_all(void) {
    for (int i = 1; i < 256; i++) {
        if (sent[i].what == SENT_KEY) {
            game_key_up((uint8_t)i, sent[i].key);
        }
        sent[i].what = SENT_NONE;
    }
    mods           = 0;
    fn_held        = false;
    pointer_dirs   = 0;
    badge_spaces   = 0;
    usb_space_down = false;
    key_buttons    = 0;
    repeat.index   = 0;
    buttons_update();
}

// Fn + arrows: 30 pixels a second at first, 240 after a second.
static void pointer_pump(int64_t now) {
    if (pointer_dirs == 0) {
        return;
    }
    const float dt   = (float)(now - pointer_last_us) / 1e6f;
    float       held = (float)(now - pointer_since_us) / 1e6f;
    pointer_last_us  = now;
    if (held > 1.0f) {
        held = 1.0f;
    }
    const float speed = 30.0f + 210.0f * held * held;
    const int   dx    = ((pointer_dirs & 2) != 0) - ((pointer_dirs & 1) != 0);
    const int   dy    = ((pointer_dirs & 8) != 0) - ((pointer_dirs & 4) != 0);
    pointer_fx       += (float)dx * speed * dt;
    pointer_fy       += (float)dy * speed * dt;
    const int ix      = (int)pointer_fx;
    const int iy      = (int)pointer_fy;
    pointer_fx       -= (float)ix;
    pointer_fy       -= (float)iy;
    pointer_move(ix, iy);
}

static void usb_mouse_pump(void) {
    badge_hid_state_t st;
    badge_hid_take_state(&st, true, false);
    if (!st.mouse_seen) {
        usb_seen = false;
        return;
    }
    if (!usb_seen) {
        usb_seen        = true;
        usb_last_x      = st.mouse_x;
        usb_last_y      = st.mouse_y;
        usb_last_scroll = st.mouse_scroll;
    }
    usb_acc_x  += st.mouse_x - usb_last_x;
    usb_acc_y  += st.mouse_y - usb_last_y;
    usb_last_x  = st.mouse_x;
    usb_last_y  = st.mouse_y;
    const int dx = usb_acc_x / USB_MOUSE_DIV;
    const int dy = usb_acc_y / USB_MOUSE_DIV;
    usb_acc_x   -= dx * USB_MOUSE_DIV;
    usb_acc_y   -= dy * USB_MOUSE_DIV;
    pointer_move(dx, dy);

    const int scroll = st.mouse_scroll - usb_last_scroll;
    usb_last_scroll  = st.mouse_scroll;
    if (scroll != 0) {
        mouse_set_scroll_from_hw(scroll > 0 ? -1 : 1);
    }

    // A button that went down and up between two looks is still a click:
    // it is down for this look, and up at the next.
    const uint8_t down = st.mouse.buttons.val | st.mouse_pressed;
    usb_buttons        = ((down & 1) ? MOUSE_BUTTON_MASK_LEFT : 0) | ((down & 2) ? MOUSE_BUTTON_MASK_RIGHT : 0);
    buttons_update();
}

// --- from the BSP's queue to the game task ---

// The BSP's queue has 32 places and what does not fit is lost; the game does
// not look while it works out a turn. A task takes the events at once and
// keeps the ones the game wants in a larger queue (tanmatsu-shadowwarrior,
// port/sw_input.c, drain_task()).
static QueueHandle_t bsp_queue, game_queue;
static TaskHandle_t  drain_handle;
static atomic_bool   events_lost;
static atomic_bool   stopping;

static void drain_task(void* arg) {
    (void)arg;
    bsp_input_event_t event;
    while (!atomic_load(&stopping)) {
        if (xQueueReceive(bsp_queue, &event, pdMS_TO_TICKS(100)) != pdTRUE) {
            continue;
        }
        bool wanted = false;
        switch (event.type) {
            case INPUT_EVENT_TYPE_SCANCODE:
                wanted = true;
                break;
            case INPUT_EVENT_TYPE_ACTION:
                // Here, not on the game task: it must also work while the
                // game is busy or hangs.
                if (event.args_action.type == BSP_INPUT_ACTION_TYPE_POWER_BUTTON && event.args_action.state) {
                    moo_tanmatsu_leave();
                }
                break;
            case INPUT_EVENT_TYPE_NAVIGATION:
                switch (event.args_navigation.key) {
                    case BSP_INPUT_NAVIGATION_KEY_SPACE_L:
                    case BSP_INPUT_NAVIGATION_KEY_SPACE_M:
                    case BSP_INPUT_NAVIGATION_KEY_SPACE_R:
                    case BSP_INPUT_NAVIGATION_KEY_VOLUME_UP:
                    case BSP_INPUT_NAVIGATION_KEY_VOLUME_DOWN:
                        wanted = true;
                        break;
                    default:
                        break;
                }
                break;
            default:
                break;
        }
        if (wanted && xQueueSend(game_queue, &event, 0) != pdTRUE) {
            atomic_store(&events_lost, true);
        }
    }
    drain_handle = NULL;
    vTaskDelete(NULL);
}

void hw_input_start(void) {
    if (game_queue != NULL) {
        return;
    }
    if (bsp_input_get_queue(&bsp_queue) != ESP_OK || bsp_queue == NULL) {
        ESP_LOGE(TAG, "No input queue");
        return;
    }
    game_queue = xQueueCreate(128, sizeof(bsp_input_event_t));
    if (game_queue == NULL) {
        ESP_LOGE(TAG, "No memory for the input queue");
        return;
    }
    // The key that started the app in the launcher is not for the game.
    xQueueReset(bsp_queue);
    xTaskCreatePinnedToCore(drain_task, "moo-input", 3072, NULL, 6, &drain_handle, 1);
    // A USB keyboard sends its keys through the same queue; a mouse is read
    // in usb_mouse_pump().
    if (bsp_power_set_usb_host_boost_enabled(true) == ESP_OK && badge_hid_init(bsp_queue) != ESP_OK) {
        ESP_LOGW(TAG, "No USB host");
        bsp_power_set_usb_host_boost_enabled(false);
    }
    mouse_set_xy_from_hw(mouse_w / 2, mouse_h / 2);
}

void hw_input_stop(void) {
    atomic_store(&stopping, true);
    if (xTaskGetCurrentTaskHandle() == drain_handle) {
        return;  // it ends after this event
    }
    for (int i = 0; i < 30 && drain_handle != NULL; i++) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void hw_input_pump(void) {
    if (game_queue == NULL) {
        return;
    }
    if (atomic_exchange(&events_lost, false)) {
        ESP_LOGW(TAG, "Input events lost: letting go of every key");
        release_all();
    }
    bsp_input_event_t event;
    while (xQueueReceive(game_queue, &event, 0) == pdTRUE) {
        if (event.type == INPUT_EVENT_TYPE_SCANCODE) {
            handle_scancode(event.args_scancode.scancode);
        } else if (event.type == INPUT_EVENT_TYPE_NAVIGATION) {
            handle_navigation(&event.args_navigation);
        }
    }
    const int64_t now = esp_timer_get_time();
    if (repeat.index != 0 && now >= repeat.next_us) {
        repeat.next_us = now + REPEAT_RATE_US;
        if (repeat_enabled) {
            press(repeat.key, repeat.ch, repeat.shifted);
        }
    }
    pointer_pump(now);
    usb_mouse_pump();
}

// --- 1oom's input functions (src/hw.h) ---

void hw_textinput_start(void) {
    text_input = true;
}

void hw_textinput_stop(void) {
    text_input = false;
}

bool hw_kbd_set_repeat(bool enabled) {
    repeat_enabled = enabled;
    return true;
}

void hw_mouse_set_xy(int mx, int my) {
    mouse_set_xy_from_hw(mx, my);
}
