/*
 * ios3ds launcher v2 - a small software renderer for the legacy iOS look.
 *
 * The 3DS screens are 400x240 (top) and 320x240 (bottom).  Everything is
 * laid out on a logical 320x240 canvas; the top screen centres that canvas
 * and fills the extra width with a device bezel, the bottom screen shows it
 * 1:1 so touch coordinates are the logical coordinates.
 *
 * Pixel format: libctru's default framebuffer is BGR8 (three bytes, blue
 * first), see the 24-bit bitmap example in libctru.  Colours in this file
 * are 0xRRGGBB.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define UI_W 320
#define UI_H 240

typedef uint32_t ui_color_t;
#define UI_RGB(r, g, b) (((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))

typedef struct {
    uint8_t *fb;
    int sw, sh;                 /* physical screen */
    int ox, oy;                 /* logical canvas origin in the framebuffer */
    int clip_x, clip_y, clip_w, clip_h;
    bool bgr;
} ui_t;

void ui_init(ui_t *u, uint8_t *fb, int sw, int sh, int ox, int oy);
void ui_clip(ui_t *u, int x, int y, int w, int h);
void ui_unclip(ui_t *u);

void ui_px(ui_t *u, int x, int y, ui_color_t c);
void ui_fill(ui_t *u, int x, int y, int w, int h, ui_color_t c);
void ui_grad_v(ui_t *u, int x, int y, int w, int h, ui_color_t top, ui_color_t bottom);
void ui_grad_h(ui_t *u, int x, int y, int w, int h, ui_color_t left, ui_color_t right);
void ui_hline(ui_t *u, int x, int y, int w, ui_color_t c);
void ui_vline(ui_t *u, int x, int y, int h, ui_color_t c);
void ui_stitch_hline(ui_t *u, int x, int y, int w, ui_color_t c);
void ui_stitch_vline(ui_t *u, int x, int y, int h, ui_color_t c);
void ui_round_rect(ui_t *u, int x, int y, int w, int h, int r, ui_color_t c);
void ui_round_rect_grad(ui_t *u, int x, int y, int w, int h, int r,
                        ui_color_t top, ui_color_t bottom);
void ui_round_box(ui_t *u, int x, int y, int w, int h, int r,
                  ui_color_t top, ui_color_t bottom, ui_color_t border);
void ui_circle(ui_t *u, int cx, int cy, int r, ui_color_t c);
void ui_circle_grad(ui_t *u, int cx, int cy, int r, ui_color_t top, ui_color_t bottom);
void ui_ring(ui_t *u, int cx, int cy, int r, int thickness, ui_color_t c);
void ui_arc(ui_t *u, int cx, int cy, int r, int thickness,
            int start_deg, int end_deg, ui_color_t c);
void ui_triangle(ui_t *u, int x, int y, int w, int h, ui_color_t c);

int ui_text_width(const char *s, int scale);
int ui_text_height(int scale);
void ui_text(ui_t *u, int x, int y, const char *s, int scale, ui_color_t c);
void ui_text_sh(ui_t *u, int x, int y, const char *s, int scale,
                ui_color_t c, ui_color_t shadow);
void ui_text_center(ui_t *u, int cx, int y, const char *s, int scale, ui_color_t c);
void ui_text_center_sh(ui_t *u, int cx, int y, const char *s, int scale,
                       ui_color_t c, ui_color_t shadow);

/* Legacy-iOS style home-screen icons, drawn with primitives only. */
void ui_icon_boot(ui_t *u, int x, int y, int size, int number, bool dim);
void ui_icon_info(ui_t *u, int x, int y, int size);
void ui_icon_update(ui_t *u, int x, int y, int size, bool available);
void ui_icon_exit(ui_t *u, int x, int y, int size);
void ui_icon_luma(ui_t *u, int x, int y, int size);
void ui_icon_refresh(ui_t *u, int x, int y, int size);
void ui_icon_folder(ui_t *u, int x, int y, int size, bool dim);

/* A glossy iOS button, text is centred. */
void ui_button(ui_t *u, int x, int y, int w, int h, const char *label, bool pressed);

/* The pinstriped home-screen wallpaper + a subtle top-to-bottom shade. */
void ui_wallpaper(ui_t *u);

/* iOS 6 slate/felt dock: dark brown leather, rounded, with a stitched seam. */
void ui_felt_dock(ui_t *u, int x, int y, int w, int h);
