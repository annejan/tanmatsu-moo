// SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
// SPDX-License-Identifier: GPL-2.0-only
//
// 1oom's video functions (src/hw.h) for the Tanmatsu.
//
// The engine draws 8-bit pictures of 320x200 into a back buffer and asks for
// it to be shown. Here the picture goes through the palette into one of
// three RGB565 pictures, and the port kit's present task scales and turns it
// with the PPA. A palette change shows the last picture again in the new
// colours, as a VGA card does: the engine's fades draw nothing.

#include "config.h"

#include <string.h>

#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "hw.h"
#include "hw_port.h"
#include "palette.h"
#include "tpk_display.h"

static const char TAG[] = "moo-video";

#define NUM_VIDEOBUF 4  // back, front, page 2, page 3
#define NUM_PICTURES 3  // the mailbox holds two at most

static struct {
    uint8_t*  buf[NUM_VIDEOBUF];
    uint16_t* pic[NUM_PICTURES];
    int       w, h;
    int       bufi;
    int       next_pic;
    bool      display_started;
    uint8_t*  shown;  // the 8-bit picture that is on the screen
} video;

// The palette as RGB565, read for every pixel: internal RAM.
static DRAM_ATTR uint16_t lut[256];
static uint32_t           frames;

static void lut_update(int first, int num) {
    const uint8_t* p = &ui_palette[first * 3];
    for (int i = first; i < first + num; i++, p += 3) {
        // 6 bits a colour
        lut[i] = (uint16_t)(((p[0] & 0x3f) >> 1) << 11 | (p[1] & 0x3f) << 5 | (p[2] & 0x3f) >> 1);
    }
}

static void present(uint8_t* src) {
    if (src == NULL || !video.display_started) {
        return;
    }
    uint16_t* pic = NULL;
    for (int i = 0; i < NUM_PICTURES && pic == NULL; i++) {
        uint16_t* candidate = video.pic[(video.next_pic + i) % NUM_PICTURES];
        if (!tpk_display_picture_busy(candidate)) {
            pic            = candidate;
            video.next_pic = (video.next_pic + i + 1) % NUM_PICTURES;
        }
    }
    if (pic == NULL) {
        return;  // cannot happen with three pictures
    }
    const int      n = video.w * video.h;
    const uint8_t* s = src;
    uint16_t*      d = pic;
    for (int i = 0; i < n; i++) {
        d[i] = lut[s[i]];
    }
    video.shown = src;
    frames++;
    tpk_display_present_async(pic);
}

// 320x200 was shown on a 4:3 screen: pixels 1.2 times as high as wide
// (640x480 on the panel). Wide: square pixels, which fill the panel's width
// (760x475) and make the picture a little flat.
static bool wide;

static float aspect_of(int w, int h) {
    return (wide || w * 3 == h * 4) ? 1.0f : 1.2f;
}

void hw_video_toggle_wide(void) {
    if (!video.display_started) {
        return;
    }
    wide = !wide;
    tpk_display_present_wait();
    tpk_display_set_pixel_aspect(aspect_of(video.w, video.h));
    tpk_display_set_picture_size((size_t)video.w, (size_t)video.h);
    ESP_LOGI(TAG, "Picture: %s", wide ? "wide" : "4:3");
    present(video.shown);
}

uint32_t hw_video_take_frames(void) {
    const uint32_t n = frames;
    frames           = 0;
    return n;
}

int hw_video_init(int w, int h) {
    if (video.buf[0] != NULL && video.w == w && video.h == h) {
        return 0;
    }
    tpk_display_present_wait();
    for (int i = 0; i < NUM_VIDEOBUF; i++) {
        heap_caps_free(video.buf[i]);
        video.buf[i] = heap_caps_calloc(1, (size_t)w * h, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (video.buf[i] == NULL) {
            ESP_LOGE(TAG, "No memory for a %dx%d page", w, h);
            return -1;
        }
    }
    for (int i = 0; i < NUM_PICTURES; i++) {
        heap_caps_free(video.pic[i]);
        video.pic[i] = tpk_display_alloc_buffer((size_t)w, (size_t)h);
        if (video.pic[i] == NULL) {
            ESP_LOGE(TAG, "No memory for a %dx%d picture", w, h);
            return -1;
        }
    }
    // Before the size: the size works out where the picture lands.
    tpk_display_set_pixel_aspect(aspect_of(w, h));
    esp_err_t res;
    if (!video.display_started) {
        res = tpk_display_init((size_t)w, (size_t)h);
    } else {
        res = tpk_display_set_picture_size((size_t)w, (size_t)h);
    }
    if (res != ESP_OK) {
        ESP_LOGE(TAG, "The display did not start: %s", esp_err_to_name(res));
        return -1;
    }
    video.display_started = true;
    video.w               = w;
    video.h               = h;
    video.bufi            = 0;
    video.shown           = NULL;
    hw_input_set_mouse_limits(w, h);
    ESP_LOGI(TAG, "Video %dx%d", w, h);
    return 0;
}

void hw_video_shutdown(void) {
    // The pictures stay: the present task may still read one.
}

void hw_video_set_palette(const uint8_t* pal, int first, int num) {
    ui_palette_set(pal, first, num);
    lut_update(first, num);
    present(video.shown);
}

void hw_video_set_palette_color(int i, uint8_t r, uint8_t g, uint8_t b) {
    ui_palette_set_color(i, r, g, b);
}

void hw_video_refresh_palette(void) {
    lut_update(0, 256);
    present(video.shown);
}

uint8_t* hw_video_get_buf(void) {
    return video.buf[video.bufi];
}

uint8_t* hw_video_get_buf_front(void) {
    return video.buf[video.bufi ^ 1];
}

uint8_t* hw_video_draw_buf(void) {
    present(video.buf[video.bufi]);
    video.bufi ^= 1;
    return video.buf[video.bufi];
}

void hw_video_redraw_front(void) {
    present(video.buf[video.bufi ^ 1]);
}

void hw_video_copy_buf(void) {
    memcpy(video.buf[video.bufi], video.buf[video.bufi ^ 1], (size_t)video.w * video.h);
}

void hw_video_copy_buf_out(uint8_t* buf) {
    memcpy(buf, video.buf[video.bufi], (size_t)video.w * video.h);
}

void hw_video_copy_back_to_page2(void) {
    memcpy(video.buf[2], video.buf[video.bufi], (size_t)video.w * video.h);
}

void hw_video_copy_back_from_page2(void) {
    memcpy(video.buf[video.bufi], video.buf[2], (size_t)video.w * video.h);
}

void hw_video_copy_back_to_page3(void) {
    memcpy(video.buf[3], video.buf[video.bufi], (size_t)video.w * video.h);
}

void hw_video_copy_back_from_page3(void) {
    memcpy(video.buf[video.bufi], video.buf[3], (size_t)video.w * video.h);
}
