/*
 * ios3ds launcher v2 - software UI renderer.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../../boot/common/font8x8_basic.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

/* libctru's gfxInitDefault() gives BGR8: byte 0 is blue. */
#ifndef UI_BGR
#define UI_BGR 1
#endif

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static int isqrt_i(int v)
{
    int r = 0;
    while ((r + 1) * (r + 1) <= v) r++;
    return r;
}

static ui_color_t lighten(ui_color_t c, int n)
{
    int r = (int)((c >> 16) & 0xFF) + n, g = (int)((c >> 8) & 0xFF) + n, b = (int)(c & 0xFF) + n;
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    return UI_RGB(r, g, b);
}

static ui_color_t mix(ui_color_t a, ui_color_t b, int t, int n)
{
    int r = (int)((a >> 16) & 0xFF), g = (int)((a >> 8) & 0xFF), bl = (int)(a & 0xFF);
    int r2 = (int)((b >> 16) & 0xFF), g2 = (int)((b >> 8) & 0xFF), b2 = (int)(b & 0xFF);
    if (n <= 0) return a;
    r += (r2 - r) * t / n;
    g += (g2 - g) * t / n;
    bl += (b2 - bl) * t / n;
    return UI_RGB(r, g, bl);
}

void ui_init(ui_t *u, uint8_t *fb, int sw, int sh, int ox, int oy)
{
    u->fb = fb;
    u->sw = sw;
    u->sh = sh;
    u->ox = ox;
    u->oy = oy;
    u->clip_x = 0;
    u->clip_y = 0;
    u->clip_w = UI_W;
    u->clip_h = UI_H;
    u->bgr = UI_BGR != 0;
}

void ui_clip(ui_t *u, int x, int y, int w, int h)
{
    int x0 = x > u->clip_x ? x : u->clip_x;
    int y0 = y > u->clip_y ? y : u->clip_y;
    int x1 = x + w < u->clip_x + u->clip_w ? x + w : u->clip_x + u->clip_w;
    int y1 = y + h < u->clip_y + u->clip_h ? y + h : u->clip_y + u->clip_h;
    u->clip_x = clampi(x0, 0, UI_W);
    u->clip_y = clampi(y0, 0, UI_H);
    u->clip_w = clampi(x1 - u->clip_x, 0, UI_W - u->clip_x);
    u->clip_h = clampi(y1 - u->clip_y, 0, UI_H - u->clip_y);
}

void ui_unclip(ui_t *u)
{
    u->clip_x = 0;
    u->clip_y = 0;
    u->clip_w = UI_W;
    u->clip_h = UI_H;
}

void ui_px(ui_t *u, int x, int y, ui_color_t c)
{
    if (x < u->clip_x || y < u->clip_y ||
        x >= u->clip_x + u->clip_w || y >= u->clip_y + u->clip_h) return;
    int px = u->ox + x, py = u->oy + y;
    if (px < 0 || py < 0 || px >= u->sw || py >= u->sh) return;
    uint8_t *p = u->fb + ((size_t)py * u->sw + px) * 3;
    if (u->bgr) {
        p[0] = (uint8_t)(c & 0xFF);
        p[1] = (uint8_t)((c >> 8) & 0xFF);
        p[2] = (uint8_t)((c >> 16) & 0xFF);
    } else {
        p[0] = (uint8_t)((c >> 16) & 0xFF);
        p[1] = (uint8_t)((c >> 8) & 0xFF);
        p[2] = (uint8_t)(c & 0xFF);
    }
}

void ui_fill(ui_t *u, int x, int y, int w, int h, ui_color_t c)
{
    if (w <= 0 || h <= 0) return;
    int x0 = clampi(x, u->clip_x, u->clip_x + u->clip_w);
    int y0 = clampi(y, u->clip_y, u->clip_y + u->clip_h);
    int x1 = clampi(x + w, u->clip_x, u->clip_x + u->clip_w);
    int y1 = clampi(y + h, u->clip_y, u->clip_y + u->clip_h);
    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++)
            ui_px(u, xx, yy, c);
}

void ui_grad_v(ui_t *u, int x, int y, int w, int h, ui_color_t top, ui_color_t bottom)
{
    if (w <= 0 || h <= 0) return;
    for (int i = 0; i < h; i++)
        ui_fill(u, x, y + i, w, 1, mix(top, bottom, i, h > 1 ? h - 1 : 1));
}

void ui_grad_h(ui_t *u, int x, int y, int w, int h, ui_color_t left, ui_color_t right)
{
    if (w <= 0 || h <= 0) return;
    for (int i = 0; i < w; i++)
        ui_fill(u, x + i, y, 1, h, mix(left, right, i, w > 1 ? w - 1 : 1));
}

void ui_hline(ui_t *u, int x, int y, int w, ui_color_t c) { ui_fill(u, x, y, w, 1, c); }
void ui_vline(ui_t *u, int x, int y, int h, ui_color_t c) { ui_fill(u, x, y, 1, h, c); }

void ui_stitch_hline(ui_t *u, int x, int y, int w, ui_color_t c)
{
    for (int i = 0; i < w; i += 4) ui_fill(u, x + i, y, i + 2 <= w ? 2 : 1, 1, c);
}

void ui_stitch_vline(ui_t *u, int x, int y, int h, ui_color_t c)
{
    for (int i = 0; i < h; i += 4) ui_fill(u, x, y + i, 1, i + 2 <= h ? 2 : 1, c);
}

void ui_round_rect_grad(ui_t *u, int x, int y, int w, int h, int r,
                        ui_color_t top, ui_color_t bottom)
{
    if (w <= 0 || h <= 0) return;
    if (r < 1) r = 1;
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    for (int yy = 0; yy < h; yy++) {
        int inset = 0;
        int dy = yy < r ? r - yy - 1 : yy >= h - r ? yy - (h - r) : 0;
        if (dy > 0) {
            int dx = isqrt_i(r * r - dy * dy);
            inset = r - dx;
            if (inset < 0) inset = 0;
        }
        int ww = w - inset * 2;
        if (ww > 0)
            ui_fill(u, x + inset, y + yy, ww, 1,
                    mix(top, bottom, yy, h > 1 ? h - 1 : 1));
    }
}

void ui_round_rect(ui_t *u, int x, int y, int w, int h, int r, ui_color_t c)
{
    ui_round_rect_grad(u, x, y, w, h, r, c, c);
}

void ui_round_box(ui_t *u, int x, int y, int w, int h, int r,
                  ui_color_t top, ui_color_t bottom, ui_color_t border)
{
    ui_round_rect(u, x, y, w, h, r, border);
    if (w > 2 && h > 2)
        ui_round_rect_grad(u, x + 1, y + 1, w - 2, h - 2, r > 1 ? r - 1 : 1, top, bottom);
}

void ui_circle_grad(ui_t *u, int cx, int cy, int r, ui_color_t top, ui_color_t bottom)
{
    if (r <= 0) return;
    for (int yy = -r; yy <= r; yy++) {
        int dx = isqrt_i(r * r - yy * yy);
        ui_fill(u, cx - dx, cy + yy, dx * 2 + 1, 1,
                mix(top, bottom, yy + r, r * 2));
    }
}

void ui_circle(ui_t *u, int cx, int cy, int r, ui_color_t c)
{
    ui_circle_grad(u, cx, cy, r, c, c);
}

void ui_ring(ui_t *u, int cx, int cy, int r, int thickness, ui_color_t c)
{
    if (r <= 0 || thickness <= 0) return;
    int inner = r - thickness;
    if (inner < 0) inner = 0;
    for (int yy = -r; yy <= r; yy++) {
        int xo = isqrt_i(r * r - yy * yy);
        for (int xx = -xo; xx <= xo; xx++) {
            int d2 = xx * xx + yy * yy;
            if (d2 >= inner * inner && d2 <= r * r) ui_px(u, cx + xx, cy + yy, c);
        }
    }
}

void ui_arc(ui_t *u, int cx, int cy, int r, int thickness,
            int start_deg, int end_deg, ui_color_t c)
{
    if (r <= 0 || thickness <= 0 || end_deg <= start_deg) return;
    float step = 0.75f / (float)(r > 0 ? r : 1);
    if (step < 0.02f) step = 0.02f;
    if (step > 0.15f) step = 0.15f;
    int tr = thickness / 2;
    for (float a = (float)start_deg * (float)M_PI / 180.0f;
         a <= (float)end_deg * (float)M_PI / 180.0f; a += step) {
        int px = cx + (int)(cosf(a) * (float)r);
        int py = cy + (int)(sinf(a) * (float)r);
        ui_circle(u, px, py, tr > 0 ? tr : 1, c);
    }
}

void ui_triangle(ui_t *u, int x, int y, int w, int h, ui_color_t c)
{
    if (w <= 0 || h <= 0) return;
    for (int yy = 0; yy < h; yy++) {
        int ww = w * (h - yy) / h;
        ui_fill(u, x + (w - ww) / 2, y + yy, ww, 1, c);
    }
}

int ui_text_width(const char *s, int scale)
{
    if (!s || !*s) return 0;
    if (scale < 1) scale = 1;
    int best = 0, cur = 0;
    for (const char *p = s; *p; p++) {
        if (*p == '\n') {
            if (cur > best) best = cur;
            cur = 0;
        } else {
            cur += 8 * scale;
        }
    }
    return cur > best ? cur : best;
}

int ui_text_height(int scale) { return (scale < 1 ? 1 : scale) * 8; }

void ui_text(ui_t *u, int x, int y, const char *s, int scale, ui_color_t c)
{
    if (!s || scale < 1) return;
    int cx = x;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (*p == '\n') {
            cx = x;
            y += 9 * scale;
            continue;
        }
        const unsigned char *g = font8x8_basic[*p & 0x7F];
        for (int yy = 0; yy < 8; yy++)
            for (int xx = 0; xx < 8; xx++)
                if ((g[yy] >> xx) & 1)
                    ui_fill(u, cx + xx * scale, y + yy * scale, scale, scale, c);
        cx += 8 * scale;
    }
}

void ui_text_sh(ui_t *u, int x, int y, const char *s, int scale,
                ui_color_t c, ui_color_t shadow)
{
    ui_text(u, x + (scale > 1 ? 1 : 1), y + 1, s, scale, shadow);
    ui_text(u, x, y, s, scale, c);
}

void ui_text_center(ui_t *u, int cx, int y, const char *s, int scale, ui_color_t c)
{
    ui_text(u, cx - ui_text_width(s, scale) / 2, y, s, scale, c);
}

void ui_text_center_sh(ui_t *u, int cx, int y, const char *s, int scale,
                       ui_color_t c, ui_color_t shadow)
{
    int x = cx - ui_text_width(s, scale) / 2;
    ui_text_sh(u, x, y, s, scale, c, shadow);
}

void ui_icon_boot(ui_t *u, int x, int y, int size, int number, bool dim)
{
    /* iOS 6 slate/felt: main slate blue, slots green/purple/gold */
    static const ui_color_t tops[4] = {
        UI_RGB(0x7e, 0x9a, 0xb5), UI_RGB(0x8c, 0xaf, 0x8a),
        UI_RGB(0xa9, 0x8c, 0xb5), UI_RGB(0xc9, 0xa2, 0x6b),
    };
    static const ui_color_t bots[4] = {
        UI_RGB(0x2b, 0x43, 0x58), UI_RGB(0x3d, 0x64, 0x3c),
        UI_RGB(0x57, 0x3a, 0x64), UI_RGB(0x7a, 0x54, 0x24),
    };
    static const ui_color_t bords[4] = {
        UI_RGB(0x1a, 0x2c, 0x3b), UI_RGB(0x22, 0x3d, 0x22),
        UI_RGB(0x33, 0x22, 0x3b), UI_RGB(0x46, 0x30, 0x15),
    };
    int ci = number & 3;
    ui_color_t top = dim ? UI_RGB(0x8e, 0x97, 0xa5) : tops[ci];
    ui_color_t bot = dim ? UI_RGB(0x4d, 0x57, 0x66) : bots[ci];
    ui_round_box(u, x, y, size, size, size / 6, top, bot,
                 dim ? UI_RGB(0x30, 0x38, 0x43) : bords[ci]);
    /* glass highlight */
    ui_round_rect_grad(u, x + 2, y + 2, size - 4, size / 2, size / 8,
                       dim ? UI_RGB(0xa8, 0xb0, 0xbb) : lighten(top, 0x24), top);
    /* the device */
    int dw = size * 56 / 100, dh = size * 66 / 100;
    int dx = x + (size - dw) / 2, dy = y + size * 16 / 100;
    ui_round_rect(u, dx, dy, dw, dh, size / 12,
                  dim ? UI_RGB(0xdf, 0xe3, 0xe8) : UI_RGB(0xf4, 0xf7, 0xfb));
    ui_round_rect(u, dx + 3, dy + 4, dw - 6, dh - 13, 2,
                  dim ? UI_RGB(0x53, 0x5d, 0x6b) : UI_RGB(0x1c, 0x45, 0x79));
    ui_circle(u, dx + dw / 2, dy + dh - 6, 2,
              dim ? UI_RGB(0xa9, 0xaf, 0xb7) : UI_RGB(0x9b, 0xa8, 0xb8));
    char n[8];
    if (number == 0) snprintf(n, sizeof n, "4.2.1");
    else {
        n[0] = (char)('0' + ((number + 1) % 10));
        n[1] = 0;
    }
    ui_text_center_sh(u, x + size / 2, y + size - 13, n, 1,
                      UI_RGB(0xff, 0xff, 0xff), UI_RGB(0x10, 0x30, 0x60));
}

void ui_icon_info(ui_t *u, int x, int y, int size)
{
    int r = size / 2;
    ui_circle_grad(u, x + r, y + r, r, UI_RGB(0x8b, 0xc9, 0xff), UI_RGB(0x1c, 0x62, 0xc5));
    ui_circle(u, x + r, y + r, r - 2, UI_RGB(0x2f, 0x7d, 0xd8));
    int cx = x + r, cy = y + r;
    ui_circle(u, cx, cy - size / 5, size / 16 + 1, UI_RGB(0xff, 0xff, 0xff));
    ui_fill(u, cx - size / 16, cy - size / 16, size / 8 + 1, size * 30 / 100,
            UI_RGB(0xff, 0xff, 0xff));
}

void ui_icon_update(ui_t *u, int x, int y, int size, bool available)
{
    int r = size / 2;
    int cx = x + r, cy = y + r;
    ui_circle_grad(u, cx, cy, r,
                   available ? UI_RGB(0xa7, 0xe3, 0x8a) : UI_RGB(0x9b, 0xd4, 0x8d),
                   available ? UI_RGB(0x1f, 0x8b, 0x3c) : UI_RGB(0x2f, 0x75, 0x35));
    int rr = size * 27 / 100;
    ui_arc(u, cx, cy, rr, size / 9, 40, 320, UI_RGB(0xff, 0xff, 0xff));
    int ax = cx + (int)(cosf(40.0f * (float)M_PI / 180.0f) * rr);
    int ay = cy + (int)(sinf(40.0f * (float)M_PI / 180.0f) * rr);
    ui_triangle(u, ax - size / 10, ay - size / 10, size / 5, size / 4,
                UI_RGB(0xff, 0xff, 0xff));
    if (available) ui_circle(u, cx + size / 3, cy - size / 3, size / 9, UI_RGB(0xff, 0x3b, 0x30));
}

void ui_icon_exit(ui_t *u, int x, int y, int size)
{
    int r = size / 2;
    int cx = x + r, cy = y + r;
    ui_circle_grad(u, cx, cy, r, UI_RGB(0xff, 0x9c, 0x92), UI_RGB(0xbf, 0x2b, 0x22));
    ui_arc(u, cx, cy + size / 18, size * 26 / 100, size / 9, 120, 420,
           UI_RGB(0xff, 0xff, 0xff));
    ui_fill(u, cx - size / 18, cy - size * 30 / 100, size / 9 + 1, size * 26 / 100,
            UI_RGB(0xff, 0xff, 0xff));
}

void ui_icon_luma(ui_t *u, int x, int y, int size)
{
    int r = size / 2;
    int cx = x + r, cy = y + r;
    ui_circle_grad(u, cx, cy, r, UI_RGB(0xd9, 0xb4, 0xff), UI_RGB(0x6a, 0x2e, 0xb8));
    /* a curved restore arrow */
    ui_arc(u, cx, cy, size * 26 / 100, size / 10, -90, 190, UI_RGB(0xff, 0xff, 0xff));
    ui_triangle(u, cx - size * 30 / 100, cy - size * 34 / 100,
                size / 4, size / 4, UI_RGB(0xff, 0xff, 0xff));
}

void ui_icon_refresh(ui_t *u, int x, int y, int size)
{
    int r = size / 2;
    int cx = x + r, cy = y + r;
    ui_circle_grad(u, cx, cy, r, UI_RGB(0xbf, 0xd6, 0xef), UI_RGB(0x3a, 0x5e, 0x8c));
    ui_arc(u, cx, cy, size * 27 / 100, size / 10, 20, 340, UI_RGB(0xff, 0xff, 0xff));
    ui_triangle(u, cx + size / 5, cy - size / 3, size / 5, size / 4,
                UI_RGB(0xff, 0xff, 0xff));
}

void ui_icon_folder(ui_t *u, int x, int y, int size, bool dim)
{
    ui_color_t top = dim ? UI_RGB(0x9a, 0xa1, 0xac) : UI_RGB(0xff, 0xd7, 0x78);
    ui_color_t bot = dim ? UI_RGB(0x62, 0x69, 0x75) : UI_RGB(0xdd, 0x93, 0x20);
    int tabw = size * 52 / 100, tabh = size * 18 / 100;
    ui_round_rect(u, x + size / 8, y + size / 5, tabw, tabh, 3, bot);
    ui_round_box(u, x + size / 8, y + size / 4, size * 76 / 100,
                 size * 52 / 100, size / 8, top, bot,
                 dim ? UI_RGB(0x42, 0x48, 0x52) : UI_RGB(0x9d, 0x67, 0x15));
}

void ui_button(ui_t *u, int x, int y, int w, int h, const char *label, bool pressed)
{
    ui_color_t top = pressed ? UI_RGB(0x2a, 0x5c, 0x8c) : UI_RGB(0x8e, 0xc6, 0xee);
    ui_color_t bot = pressed ? UI_RGB(0x12, 0x34, 0x52) : UI_RGB(0x2f, 0x6f, 0xa8);
    ui_round_box(u, x, y, w, h, h / 3, top, bot,
                 pressed ? UI_RGB(0x0b, 0x24, 0x3b) : UI_RGB(0x17, 0x3f, 0x63));
    if (!pressed) {
        ui_hline(u, x + 3, y + 2, w - 6, UI_RGB(0xd7, 0xee, 0xff));
        ui_hline(u, x + w / 3, y + h - 2, w / 3, UI_RGB(0x23, 0x59, 0x86));
    }
    ui_text_center_sh(u, x + w / 2, y + (h - 8) / 2, label, 1,
                      UI_RGB(0xff, 0xff, 0xff), UI_RGB(0x0a, 0x2a, 0x5e));
}

void ui_wallpaper(ui_t *u)
{
    ui_grad_v(u, 0, 0, UI_W, UI_H, UI_RGB(0x1f, 0x21, 0x26), UI_RGB(0x0c, 0x0d, 0x10));
    for (int y = 0; y < UI_H; y += 5) {
        ui_color_t c = ((y / 5) & 1) ? UI_RGB(0x2b, 0x2e, 0x35) : UI_RGB(0x19, 0x1b, 0x1f);
        ui_hline(u, 0, y, UI_W, c);
    }
    /* a faint slate gloss band, like the old iOS wallpaper */
    ui_grad_v(u, 0, 0, UI_W, 70, UI_RGB(0x38, 0x3c, 0x45), UI_RGB(0x1f, 0x21, 0x26));
}

void ui_felt_dock(ui_t *u, int x, int y, int w, int h)
{
    ui_round_rect(u, x, y, w, h, 13, UI_RGB(0x15, 0x0e, 0x0a));
    ui_round_rect_grad(u, x + 1, y + 1, w - 2, h - 2, 12,
                       UI_RGB(0x42, 0x30, 0x26), UI_RGB(0x2a, 0x1d, 0x16));
    ui_stitch_hline(u, x + 8, y + 5, w - 16, UI_RGB(0x7d, 0x5e, 0x48));
    ui_stitch_hline(u, x + 8, y + h - 6, w - 16, UI_RGB(0x7d, 0x5e, 0x48));
    ui_stitch_vline(u, x + 5, y + 9, h - 18, UI_RGB(0x7d, 0x5e, 0x48));
    ui_stitch_vline(u, x + w - 6, y + 9, h - 18, UI_RGB(0x7d, 0x5e, 0x48));
    ui_hline(u, x + 12, y + 2, w - 24, UI_RGB(0x68, 0x4b, 0x39));
}
