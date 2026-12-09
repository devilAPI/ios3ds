/*
 * ios3ds launcher v2: a .3dsx for the Homebrew Launcher that boots ios3ds.
 *
 * A .3dsx runs under Horizon and cannot host another kernel, and Luma3DS has
 * no "launch this .firm" call for homebrew (its firmlaunch hook always reloads
 * the file Luma itself booted from).  So the launcher swaps files on the SD
 * card and reboots; boot9strap then boots ios3ds.firm directly and the ios3ds
 * monitor's first action is to swap Luma back (boot/arm9/swap.c):
 *
 *   1. create  sdmc:/ios3ds/swap.flg
 *   2. rename  sdmc:/boot.firm          -> sdmc:/ios3ds/luma.firm
 *   3. rename  sdmc:/ios3ds/ios3ds.firm -> sdmc:/boot.firm
 *   4. reboot
 *
 * Only renames (no copies) on the SD card, so a power loss never leaves a
 * half-written boot.firm.  Nothing writes NAND.  See docs/real-hardware.md.
 *
 * v2 adds:
 *   - a legacy-iOS look (status bar, pinstripes, glossy icons/buttons)
 *   - touch (tiles, back, check/download buttons, swipe scrolling)
 *   - an Info page and an updater (release tag or main commit, see update.c)
 *   - optional multi-boot: three extra rootfs installs (slots.c)
 *
 * Before the swap, once: if sdmc:/ios3ds/nwm.code (and wifi-fw.bin) is
 * missing, the launcher reads the console's own NWM .code (the Wi-Fi
 * sysmodule, title 0004013000002D02 on NAND) through Horizon's FS, read-only,
 * and writes it there for the ARM9 Wi-Fi loader (boot/arm9/wifi/nwmcode.c).
 * docs/wifi.md section 3.  The same is done for the camera sysmodule .code.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <3ds.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "ui.h"
#include "slots.h"
#include "update.h"

#ifndef IOS3DS_LAUNCHER_CHANNEL
#define IOS3DS_LAUNCHER_CHANNEL "main"
#endif
#ifndef IOS3DS_LAUNCHER_VERSION
#define IOS3DS_LAUNCHER_VERSION "dev"
#endif
#ifndef IOS3DS_LAUNCHER_COMMIT
#define IOS3DS_LAUNCHER_COMMIT "unknown"
#endif

#define VERSION "ios3ds launcher 2"

#define FLAG "sdmc:/ios3ds/swap.flg"
#define LUMA "sdmc:/ios3ds/luma.firm"
#define SELF "sdmc:/ios3ds/ios3ds.firm"
#define BOOT "sdmc:/boot.firm"
#define NWMCODE "sdmc:/ios3ds/nwm.code"
#define NWMTMP  "sdmc:/ios3ds/nwm.code.tmp"
#define FWSTATUS "sdmc:/ios3ds/wififw-status.txt"
#define WIFIFW  "sdmc:/ios3ds/wifi-fw.bin"
#define CAMCODE "sdmc:/ios3ds/cam.code"
#define BASE "sdmc:/ios3ds"

#define NWM_TID     0x0004013000002D02ULL
#define NWM_MIN     (64u << 10)
#define NWM_MAX     (4u << 20)
#define CHUNK       (64u << 10)

/* ---- legacy-iOS palette ----------------------------------------------------- */
#define C_WHITE      UI_RGB(0xff, 0xff, 0xff)
#define C_BLACK      UI_RGB(0x00, 0x00, 0x00)
#define C_TEXT       UI_RGB(0x1d, 0x1f, 0x24)
#define C_TEXT_DIM   UI_RGB(0x6a, 0x70, 0x7a)
#define C_BLUE       UI_RGB(0x2f, 0x6f, 0xa8)
#define C_BLUE_DARK  UI_RGB(0x17, 0x3f, 0x63)
#define C_ROW_A      UI_RGB(0xfa, 0xf7, 0xf1)
#define C_ROW_B      UI_RGB(0xf1, 0xec, 0xe2)
#define C_SEP        UI_RGB(0xc9, 0xb8, 0xa3)
#define C_PANEL_TOP  UI_RGB(0xfb, 0xf8, 0xf2)
#define C_PANEL_BOT  UI_RGB(0xe7, 0xdf, 0xd3)
#define C_PANEL_EDGE UI_RGB(0x8a, 0x77, 0x65)
#define C_HALO       UI_RGB(0x6d, 0x5a, 0x4a)
#define C_GREEN      UI_RGB(0x2d, 0xa2, 0x4b)
#define C_RED        UI_RGB(0xc0, 0x30, 0x28)
#define C_YELLOW     UI_RGB(0xf4, 0xd7, 0xa1)

typedef enum { PAGE_HOME = 0, PAGE_INFO, PAGE_UPDATE } page_t;

typedef struct {
    page_t page;
    launcher_slots_t slots;
    launcher_update_t upd;
    int sel;                        /* 0..3 boot target */
    int info_scroll;
    char notice[180];
    u64 notice_until;
    bool pending_luma;
    bool have_self, have_boot, have_nwm, have_cam;
    int battery;
    char busy_title[96];
    char busy_detail[192];
    int busy_progress;
    bool busy;
    bool exit_requested;
    /* touch */
    bool touching;
    int touch_x, touch_y, touch_y0;
    bool touch_swiped;
    bool press_launch, press_back, press_check, press_download;
} app_t;

static app_t app;
static u64 g_spin;

static void draw_frame(app_t *a);
static void rescan(app_t *a);
static void build_info(app_t *a);

/* ---- small helpers ---------------------------------------------------------- */
static bool exists(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void notice(app_t *a, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(a->notice, sizeof a->notice, fmt, ap);
    va_end(ap);
    a->notice_until = osGetTime() + 5000;
}

static void set_busy(app_t *a, const char *title, const char *detail, int progress)
{
    if (title) snprintf(a->busy_title, sizeof a->busy_title, "%s", title);
    if (detail) snprintf(a->busy_detail, sizeof a->busy_detail, "%s", detail);
    a->busy_progress = clampi(progress, 0, 100);
    a->busy = true;
    draw_frame(a);
}

/* ---- status bar ------------------------------------------------------------- */
static void battery_icon(ui_t *u, app_t *a)
{
    int x = 294, y = 5;
    ui_round_rect(u, x, y, 19, 9, 2, C_WHITE);
    ui_round_rect(u, x + 1, y + 1, 17, 7, 1, UI_RGB(0x08, 0x08, 0x08));
    int level = clampi(a->battery, 0, 4);
    int w = 15 * level / 4;
    if (w > 0) {
        ui_color_t c = level <= 1 ? C_RED : level == 2 ? C_YELLOW : UI_RGB(0x8a, 0xe0, 0x72);
        ui_fill(u, x + 2, y + 2, w, 5, c);
    }
    ui_fill(u, x + 19, y + 3, 2, 3, C_WHITE);
}

static void draw_status_bar(ui_t *u, app_t *a)
{
    ui_grad_v(u, 0, 0, UI_W, 18, UI_RGB(0x30, 0x30, 0x32), UI_RGB(0x08, 0x08, 0x09));
    ui_hline(u, 0, 17, UI_W, C_BLACK);
    ui_text_sh(u, 5, 5, "ios3ds", 1, C_WHITE, UI_RGB(0x00, 0x00, 0x00));
    ui_text_center(u, 160, 5, "iOS 4.2.1", 1, UI_RGB(0xcf, 0xcf, 0xd2));

    time_t t = (time_t)(osGetTime() / 1000);
    struct tm tm;
    if (gmtime_r(&t, &tm)) {
        char clock[8];
        snprintf(clock, sizeof clock, "%02d:%02d", tm.tm_hour, tm.tm_min);
        ui_text(u, 246, 5, clock, 1, C_WHITE);
    }
    battery_icon(u, a);
}

/* ---- header (Info / Update) ------------------------------------------------- */
static void draw_header(ui_t *u, app_t *a, const char *title)
{
    draw_status_bar(u, a);
    ui_grad_v(u, 0, 18, UI_W, 30, UI_RGB(0x4a, 0x4a, 0x4e), UI_RGB(0x0f, 0x0f, 0x11));
    ui_hline(u, 0, 47, UI_W, C_BLACK);
    ui_hline(u, 0, 46, UI_W, UI_RGB(0x6d, 0x6d, 0x72));
    bool pressed = a->press_back;
    ui_button(u, 5, 22, 58, 22, "< Back", pressed);
    ui_text_center_sh(u, 162, 29, title, 1, C_WHITE, UI_RGB(0x00, 0x00, 0x00));
}

static bool back_rect(int x, int y)
{
    return x >= 3 && x < 67 && y >= 20 && y < 46;
}

/* ---- home screen ------------------------------------------------------------ */
static void tile_rect(int i, int *x, int *y)
{
    int col = i & 3, row = i >> 2;
    *x = 8 + col * 76;
    *y = 70 + row * 64;
}

static const char *tile_label(app_t *a, int i)
{
    switch (i) {
    case 0: return a->slots.slot[0].present ? "iOS 4.2.1" : "No disk";
    case 1: case 2: case 3:
        return a->slots.slot[i].present ? a->slots.slot[i].label : "Empty";
    case 4: return "Update";
    case 5: return "Info";
    case 6: return "Exit";
    default: return a->pending_luma ? "Luma" : "Rescan";
    }
}

static void draw_tile(ui_t *u, app_t *a, int i)
{
    int x, y;
    tile_rect(i, &x, &y);
    int icon = 44, ix = x + 16, iy = y;
    bool selected = (i < 4 && i == a->sel);
    bool dim = false;
    if (i < 4 && !a->slots.slot[i].present) dim = true;

    if (selected) {
        ui_round_rect(u, ix - 4, iy - 4, icon + 8, icon + 8, 14, C_HALO);
        ui_round_rect(u, ix - 2, iy - 2, icon + 4, icon + 4, 12, UI_RGB(0x74, 0x9f, 0xd6));
    }

    if (i < 4) {
        if (dim) ui_icon_folder(u, ix, iy, icon, true);
        else ui_icon_boot(u, ix, iy, icon, i, false);
        if (selected) {
            ui_circle(u, ix + icon - 5, iy + 5, 7, UI_RGB(0x1f, 0x66, 0xc1));
            ui_text(u, ix + icon - 8, iy + 1, "v", 1, C_WHITE);
        }
    } else if (i == 4) {
        ui_icon_update(u, ix, iy, icon, a->upd.state == LAUNCHER_UPDATE_AVAILABLE);
    } else if (i == 5) {
        ui_icon_info(u, ix, iy, icon);
    } else if (i == 6) {
        ui_icon_exit(u, ix, iy, icon);
    } else if (a->pending_luma) {
        ui_icon_luma(u, ix, iy, icon);
    } else {
        ui_icon_refresh(u, ix, iy, icon);
    }

    const char *label = tile_label(a, i);
    ui_color_t lc = dim ? UI_RGB(0x9a, 0xa5, 0xb5) : C_WHITE;
    /* 9 characters fit a 76 px cell; cut at a space first. */
    char fit[16];
    size_t ln = strlen(label);
    if (ln > 9) {
        memcpy(fit, label, 9);
        fit[9] = 0;
        char *sp = strrchr(fit, ' ');
        if (sp && sp != fit) *sp = 0;
    } else {
        memcpy(fit, label, ln + 1);
    }
    ui_text_center_sh(u, x + 38, y + 47, fit, 1, lc, UI_RGB(0x00, 0x00, 0x00));
}

static void draw_home(ui_t *u, app_t *a)
{
    ui_wallpaper(u);
    draw_status_bar(u, a);

    ui_text_center_sh(u, 160, 22, "ios3ds", 2, C_WHITE, UI_RGB(0x00, 0x00, 0x00));
    ui_text_center(u, 160, 41, "iOS 4.2.1 on Nintendo 3DS", 1, UI_RGB(0xb9, 0xc0, 0xca));

    u64 now = osGetTime();
    if (a->notice[0] && now < a->notice_until) {
        int tw = ui_text_width(a->notice, 1);
        int w = tw + 16;
        if (w > 308) w = 308;
        int x = (UI_W - w) / 2;
        ui_round_rect(u, x, 53, w, 13, 6, UI_RGB(0x1a, 0x11, 0x0d));
        ui_round_rect(u, x + 1, 54, w - 2, 11, 5, UI_RGB(0x2b, 0x21, 0x1c));
        ui_clip(u, x + 6, 54, w - 12, 11);
        ui_text(u, x + 8, 56, a->notice, 1, C_YELLOW);
        ui_unclip(u);
    } else if (a->pending_luma) {
        ui_text_center(u, 160, 55, "Luma restore pending - press Y or the Luma tile",
                       1, UI_RGB(0xf0, 0xb0, 0xa8));
    } else if (!a->have_boot || !a->have_self) {
        ui_text_center(u, 160, 55, !a->have_boot ? "Missing boot.firm on the SD card"
                                                 : "Missing ios3ds/ios3ds.firm",
                       1, UI_RGB(0xf0, 0xb0, 0xa8));
    } else {
        char line[80];
        snprintf(line, sizeof line, "Boot target: %s", a->slots.slot[a->sel].label);
        ui_text_center(u, 160, 55, line, 1, UI_RGB(0xb8, 0xae, 0x9f));
    }

    for (int i = 0; i < 8; i++) draw_tile(u, a, i);

    /* felt dock */
    ui_felt_dock(u, 7, 198, 306, 38);

    char label[64];
    const char *target = a->slots.slot[a->sel].label;
    snprintf(label, sizeof label, "Launch %s", target);
    bool disabled = a->pending_luma || !a->have_self || !a->have_boot ||
                    !a->slots.slot[a->sel].present;
    if (disabled) {
        ui_round_box(u, 48, 204, 224, 26, 9, UI_RGB(0x85, 0x8b, 0x94),
                     UI_RGB(0x4d, 0x53, 0x5c), UI_RGB(0x35, 0x3a, 0x41));
        ui_text_center_sh(u, 160, 213, label, 1, UI_RGB(0xc9, 0xcd, 0xd3),
                          UI_RGB(0x2c, 0x30, 0x36));
    } else {
        ui_button(u, 48, 204, 224, 26, label, a->press_launch);
    }
}

/* ---- info page -------------------------------------------------------------- */
static void payload_version(char *out, size_t n)
{
    /* read the payload once and look for our compiled-in version string */
    FILE *f = fopen(SELF, "rb");
    if (f) {
        size_t cap = 4u << 20, got = 0;
        char *buf = malloc(cap);
        if (buf) {
            got = fread(buf, 1, cap, f);
            for (size_t i = 0; i + 3 < got; i++) {
                if (!memcmp(buf + i, "m1-", 3) || !memcmp(buf + i, "v0.", 3)) {
                    size_t o = 0;
                    while (i + o < got && o + 1 < n) {
                        unsigned char c = (unsigned char)buf[i + o];
                        if (c < 0x20 || c > 0x7e || c == '"' || c == ' ') break;
                        out[o++] = (char)c;
                    }
                    out[o] = 0;
                    if (o >= 6) { free(buf); fclose(f); return; }
                }
            }
            free(buf);
        }
        fclose(f);
    }
    FILE *v = fopen(BASE "/VERSION", "r");
    if (v) {
        if (fgets(out, (int)n, v)) {
            out[strcspn(out, "\r\n")] = 0;
            fclose(v);
            if (out[0]) return;
        }
        fclose(v);
    }
    snprintf(out, n, "unknown");
}

/* build_info is written with a small fixed table; keep it easy to extend. */
static char info_lines[20][72];
static int info_count;

static void info_push(const char *fmt, ...)
{
    if (info_count >= (int)(sizeof info_lines / sizeof info_lines[0])) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(info_lines[info_count], sizeof info_lines[0], fmt, ap);
    va_end(ap);
    info_count++;
}

static void build_info(app_t *a)
{
    info_count = 0;
    char payload[64];
    payload_version(payload, sizeof payload);
    int alt = 0;
    for (int i = 1; i < SLOT_COUNT; i++) if (a->slots.slot[i].present) alt++;
    info_push("ios3ds launcher v2");
    info_push("version   %s", IOS3DS_LAUNCHER_VERSION);
    info_push("channel   %s", a->upd.channel);
    info_push("commit    %s", IOS3DS_LAUNCHER_COMMIT);
    info_push("payload   %s", payload);
    info_push("main disk %s", a->slots.slot[0].present ? "ready" : "missing");
    info_push("rootfs    %d of 3 extra found", alt);
    info_push("target    %s", a->slots.slot[a->sel].label);
    info_push("wi-fi fw  %s", a->have_nwm ? "ready" : "missing");
    info_push("camera fw %s", a->have_cam ? "ready" : "missing");
    info_push("luma      %s", a->pending_luma ? "restore pending" : "boot.firm");
    info_push("license   GPL-3.0-or-later");
    info_push("source    github.com/devilAPI/ios3ds");
    info_push("touch     tap tiles, swipe here");
}

static void draw_info(ui_t *u, app_t *a)
{
    draw_header(u, a, "Info");
    ui_grad_v(u, 0, 48, UI_W, UI_H - 48, UI_RGB(0x22, 0x24, 0x29), UI_RGB(0x0b, 0x0c, 0x0e));

    ui_round_box(u, 6, 54, 308, 148, 10, C_PANEL_TOP, C_PANEL_BOT, C_PANEL_EDGE);
    ui_clip(u, 8, 57, 304, 142);
    int visible = 13;
    int top = clampi(a->info_scroll, 0, info_count > visible ? info_count - visible : 0);
    for (int row = 0; row < visible && top + row < info_count; row++) {
        int y = 59 + row * 10;
        if (row & 1) ui_fill(u, 9, y - 1, 302, 10, C_ROW_B);
        else ui_fill(u, 9, y - 1, 302, 10, C_ROW_A);
        ui_stitch_hline(u, 9, y + 8, 302, C_SEP);
        ui_text(u, 12, y, info_lines[top + row], 1, C_TEXT);
    }
    ui_unclip(u);
    ui_stitch_hline(u, 10, 200, 300, UI_RGB(0x6d, 0x5a, 0x4a));
    ui_text_center(u, 160, 206, "Swipe or D-pad to scroll", 1, UI_RGB(0xc4, 0xb8, 0xa8));
    ui_text_center(u, 160, 220, "A launch   B back   START exit", 1, UI_RGB(0x9a, 0x90, 0x84));
}

/* ---- update page ------------------------------------------------------------ */
static int draw_wrapped(ui_t *u, int x, int y, int w, const char *text,
                        int scale, ui_color_t color, int maxlines)
{
    int line = 0, cx = x;
    const char *p = text;
    while (*p && line < maxlines) {
        while (*p == ' ') p++;
        const char *start = p;
        while (*p && *p != ' ' && *p != '\n') p++;
        int ww = (int)(p - start) * 8 * scale;
        if (*p == '\n') { p++; }
        if (cx > x && cx + ww > x + w) {
            line++;
            cx = x;
            y += 9 * scale;
            if (line >= maxlines) break;
        }
        if (ww > w) {                   /* break a long path/word */
            int per = w / (8 * scale);
            if (per < 1) per = 1;
            while ((int)(p - start) > per) {
                char part[64];
                int n = per < (int)sizeof part - 1 ? per : (int)sizeof part - 1;
                memcpy(part, start, n);
                part[n] = 0;
                ui_text(u, cx, y, part, scale, color);
                start += n;
                line++;
                y += 9 * scale;
                cx = x;
                if (line >= maxlines) return line;
            }
            ww = (int)(p - start) * 8 * scale;
        }
        if (start < p) {
            char part[96];
            int n = (int)(p - start);
            if (n > (int)sizeof part - 1) n = (int)sizeof part - 1;
            memcpy(part, start, n);
            part[n] = 0;
            ui_text(u, cx, y, part, scale, color);
            cx += ww;
            if (p[-1] == '\n') { line++; y += 9 * scale; cx = x; }
        }
        if (*p == ' ' && cx + 8 * scale <= x + w) { ui_text(u, cx, y, " ", scale, color); cx += 8 * scale; }
    }
    return line + 1;
}

static void draw_update(ui_t *u, app_t *a)
{
    draw_header(u, a, "Software Update");
    ui_grad_v(u, 0, 48, UI_W, UI_H - 48, UI_RGB(0x22, 0x24, 0x29), UI_RGB(0x0b, 0x0c, 0x0e));

    ui_round_box(u, 6, 54, 308, 128, 10, C_PANEL_TOP, C_PANEL_BOT, C_PANEL_EDGE);
    ui_icon_update(u, 18, 64, 54, a->upd.state == LAUNCHER_UPDATE_AVAILABLE);
    ui_text(u, 82, 64, "Channel:", 1, C_TEXT_DIM);
    ui_text(u, 146, 64, a->upd.channel, 1, C_TEXT);
    ui_text(u, 82, 76, "Current:", 1, C_TEXT_DIM);
    ui_text(u, 146, 76, a->upd.current[0] ? a->upd.current : "unknown", 1, C_TEXT);
    ui_text(u, 82, 88, "Latest:", 1, C_TEXT_DIM);
    ui_text(u, 146, 88, a->upd.latest[0] ? a->upd.latest : "--", 1, C_TEXT);
    ui_text(u, 82, 100, "Status:", 1, C_TEXT_DIM);
    ui_color_t sc = a->upd.state == LAUNCHER_UPDATE_AVAILABLE ? C_GREEN :
                    a->upd.state == LAUNCHER_UPDATE_ERROR ? C_RED : C_TEXT;
    ui_text(u, 146, 100, update_state_name(&a->upd), 1, sc);

    ui_stitch_hline(u, 12, 116, 296, C_SEP);
    int lines = draw_wrapped(u, 12, 122, 296, a->upd.detail[0] ? a->upd.detail
                              : "Check GitHub for a newer release or main commit.",
                              1, C_TEXT, 4);
    if (lines < 4 && a->upd.saved[0]) {
        char buf[300];
        snprintf(buf, sizeof buf, "Saved: %s", a->upd.saved);
        draw_wrapped(u, 12, 122 + lines * 9, 296, buf, 1, C_TEXT_DIM, 2);
    }

    bool can_dl = a->upd.state == LAUNCHER_UPDATE_AVAILABLE && a->upd.release_channel &&
                  a->upd.asset_url[0];
    ui_button(u, 10, 190, 146, 26, "Check Now", a->press_check);
    if (can_dl) {
        ui_button(u, 164, 190, 146, 26, "Download", a->press_download);
    } else {
        ui_round_box(u, 164, 190, 146, 26, 9, UI_RGB(0x85, 0x8b, 0x94),
                     UI_RGB(0x4d, 0x53, 0x5c), UI_RGB(0x35, 0x3a, 0x41));
        ui_text_center(u, 237, 199, "Download", 1, UI_RGB(0xb8, 0xbd, 0xc4));
    }
    ui_text_center(u, 160, 222, "A check   B back   START exit", 1, UI_RGB(0x9a, 0x90, 0x84));
}

/* ---- busy page -------------------------------------------------------------- */
static void draw_busy(ui_t *u, app_t *a)
{
    ui_wallpaper(u);
    draw_status_bar(u, a);
    ui_round_box(u, 26, 54, 268, 132, 12, C_PANEL_TOP, C_PANEL_BOT, C_PANEL_EDGE);
    ui_text_center(u, 160, 66, a->busy_title, 1, C_TEXT);
    draw_wrapped(u, 42, 86, 236, a->busy_detail, 1, C_TEXT_DIM, 4);
    int x = 42, y = 156, w = 236, h = 10;
    ui_round_rect(u, x, y, w, h, 5, UI_RGB(0xc5, 0xcb, 0xd4));
    ui_round_rect(u, x + 1, y + 1, w - 2, h - 2, 4, UI_RGB(0xee, 0xf1, 0xf5));
    int fill = (w - 4) * clampi(a->busy_progress, 0, 100) / 100;
    if (fill > 0) {
        ui_round_rect(u, x + 2, y + 2, fill, h - 4, 3, UI_RGB(0x4e, 0x9a, 0xe8));
        ui_hline(u, x + 3, y + 3, fill > 2 ? fill - 2 : 1, UI_RGB(0x9d, 0xcb, 0xf6));
    }
    char pct[16];
    snprintf(pct, sizeof pct, "%d%%", a->busy_progress);
    ui_text_center(u, 160, 170, pct, 1, C_TEXT_DIM);
    int cx = 160, cy = 202, r = 7;
    int a0 = (int)(g_spin % 360);
    ui_circle(u, cx, cy, r + 2, UI_RGB(0x2a, 0x3d, 0x58));
    ui_arc(u, cx, cy, r, 3, a0, a0 + 260, UI_RGB(0xcf, 0xe8, 0xff));
}

/* ---- frame drawing ---------------------------------------------------------- */
static void fill_top_bezel(u8 *fb, int w, int h)
{
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            if (x >= 40 && x < 360) continue;
            int d = x < 40 ? 40 - x : x - 359;
            int l = 18 - d / 3;
            if (l < 0) l = 0;
            if (y < 3 || y >= h - 3) l = 0;
            u8 *p = fb + ((size_t)y * w + x) * 3;
            p[0] = (u8)l; p[1] = (u8)l; p[2] = (u8)(l + 3);
        }
    }
    for (int y = 6; y < h - 6; y += 7) {
        for (int x = 18; x < 30; x += 3) {
            u8 *p = fb + ((size_t)y * w + x) * 3;
            p[0] = 10; p[1] = 10; p[2] = 12;
        }
        for (int x = w - 30; x < w - 18; x += 3) {
            u8 *p = fb + ((size_t)y * w + x) * 3;
            p[0] = 10; p[1] = 10; p[2] = 12;
        }
    }
}

static void draw_canvas(app_t *a, ui_t *u)
{
    if (a->busy) {
        draw_busy(u, a);
        return;
    }
    switch (a->page) {
    case PAGE_HOME: draw_home(u, a); break;
    case PAGE_INFO: draw_info(u, a); break;
    case PAGE_UPDATE: draw_update(u, a); break;
    }
}

static void draw_frame(app_t *a)
{
    u16 w = 0, h = 0;
    u8 *top = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &w, &h);
    if (top) {
        fill_top_bezel(top, w, h);
        ui_t u;
        ui_init(&u, top, w, h, (w - UI_W) / 2, 0);
        draw_canvas(a, &u);
    }
    u8 *bot = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &w, &h);
    if (bot) {
        ui_t u;
        ui_init(&u, bot, w, h, 0, 0);
        draw_canvas(a, &u);
    }
    g_spin++;
    gfxFlushBuffers();
    gfxSwapBuffers();
    gspWaitForVBlank();
}

/* ---- NWM / camera .code from NAND, read-only --------------------------------- */
static u32 nwm_arch[4];
static const u32 nwm_file[5] = { 0, 0, 1, 0x646F632E, 0x00000065 };
static const u32 nwm_file2[5] = { 0, 0, 2, 0x646F632E, 0x00000065 };
#define ARCHIVE_SAVEDATA_AND_CONTENT2_ID 0x2345678E
#define nwm_arch2 nwm_arch
static const u32 nwm_file3[3] = { 1, 0x646F632E, 0x00000065 };

typedef struct { u32 archive; const void *ap; u32 al; const void *fp; u32 fl; const char *name; } nwmpath_t;
static const nwmpath_t nwm_paths[3] = {
    { ARCHIVE_SAVEDATA_AND_CONTENT2_ID, nwm_arch2, sizeof(nwm_arch2), nwm_file3, sizeof(nwm_file3), "678E/1" },
    { ARCHIVE_SAVEDATA_AND_CONTENT, nwm_arch, sizeof(nwm_arch), nwm_file, sizeof(nwm_file), "678A/1" },
    { ARCHIVE_SAVEDATA_AND_CONTENT, nwm_arch, sizeof(nwm_arch), nwm_file2, sizeof(nwm_file2), "678A/2" },
};
static char nwm_tried[160];

#if defined(__arm__)
static Result luma_steal_session(Handle *out, const char *name)
{
    register u32 r0 __asm__("r0") = 0;
    register u32 r1 __asm__("r1") = (u32)(uintptr_t)out;
    register u32 r2 __asm__("r2") = (u32)(uintptr_t)name;
    __asm__ volatile("svc 0xB0" : "+r"(r0), "+r"(r1), "+r"(r2) : : "r3", "r12", "memory", "cc");
    return (Result)r0;
}
#else
static Result luma_steal_session(Handle *out, const char *name)
{
    (void)out; (void)name;
    return -1;
}
#endif

static bool is_luma(void)
{
    s64 v = 0;
    return R_SUCCEEDED(svcGetSystemInfo(&v, 0x10000, 0)) && v != 0;
}

typedef struct {
    bool pxi;
    Handle file, pxs;
    FSPXI_Archive arch;
    FSPXI_File pf;
} nwmsrc_t;

static Result src_open_one(nwmsrc_t *s, const nwmpath_t *p, Result *user_err)
{
    FS_Path a = { PATH_BINARY, p->al, p->ap };
    FS_Path f = { PATH_BINARY, p->fl, p->fp };
    memset(s, 0, sizeof(*s));
    Result r = *user_err = FSUSER_OpenFileDirectly(&s->file, (FS_ArchiveID)p->archive, a, f, FS_OPEN_READ, 0);
    if (R_SUCCEEDED(r)) return r;
    if (!is_luma()) return r;
    s->pxi = true;
    if (R_FAILED(r = luma_steal_session(&s->pxs, "PxiFS0"))) { s->pxs = 0; return r; }
    if (R_FAILED(r = FSPXI_OpenArchive(s->pxs, &s->arch, (FS_ArchiveID)p->archive, a))) {
        svcCloseHandle(s->pxs); s->pxs = 0; return r;
    }
    if (R_FAILED(r = FSPXI_OpenFile(s->pxs, &s->pf, s->arch, f, FS_OPEN_READ, 0))) {
        FSPXI_CloseArchive(s->pxs, s->arch); svcCloseHandle(s->pxs); s->pxs = 0; return r;
    }
    return 0;
}

static Result src_open(nwmsrc_t *s, Result *user_err)
{
    Result r = 0;
    nwm_tried[0] = 0;
    for (unsigned i = 0; i < sizeof(nwm_paths) / sizeof(nwm_paths[0]); i++) {
        if (nwm_paths[i].archive == ARCHIVE_SAVEDATA_AND_CONTENT2_ID && !is_luma()) continue;
        r = src_open_one(s, &nwm_paths[i], user_err);
        size_t n = strlen(nwm_tried);
        snprintf(nwm_tried + n, sizeof(nwm_tried) - n, "%s%s FS %08lX%s", n ? "; " : "", nwm_paths[i].name,
                 (unsigned long)*user_err, R_SUCCEEDED(r) ? " ok" : "");
        if (R_SUCCEEDED(r)) return r;
        n = strlen(nwm_tried);
        if (s->pxi) snprintf(nwm_tried + n, sizeof(nwm_tried) - n, " PXI %08lX", (unsigned long)r);
    }
    return r;
}

static Result src_size(nwmsrc_t *s, u64 *n)
{
    return s->pxi ? FSPXI_GetFileSize(s->pxs, s->pf, n) : FSFILE_GetSize(s->file, n);
}

static Result src_read(nwmsrc_t *s, u32 off, void *buf, u32 len, u32 *got)
{
    return s->pxi ? FSPXI_ReadFile(s->pxs, s->pf, got, off, buf, len)
                  : FSFILE_Read(s->file, got, off, buf, len);
}

static void src_close(nwmsrc_t *s)
{
    if (s->pxi) {
        FSPXI_CloseFile(s->pxs, s->pf);
        FSPXI_CloseArchive(s->pxs, s->arch);
        svcCloseHandle(s->pxs);
    } else {
        FSFILE_Close(s->file);
    }
}

static const char *job_status_path;

static void fw_status(const char *fmt, ...)
{
    FILE *f = fopen(job_status_path ? job_status_path : FWSTATUS, "w");
    if (!f) return;
    va_list ap;
    va_start(ap, fmt);
    fprintf(f, "%s: ", VERSION);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

typedef struct {
    const char *what;
    u64 tid[2];
    const char *dst, *tmp, *status, *alt;
    u32 min, max;
} codejob_t;

static const codejob_t job_nwm = {
    "Wi-Fi firmware (NWM .code)", { NWM_TID, 0 }, NWMCODE, NWMTMP, FWSTATUS, WIFIFW, NWM_MIN, NWM_MAX,
};
static const codejob_t job_cam_old = {
    "camera module (CAMERA .code)", { 0x0004013000001602ULL, 0 },
    CAMCODE, "sdmc:/ios3ds/cam.code.tmp", "sdmc:/ios3ds/camcode-status.txt", NULL,
    16u << 10, 4u << 20,
};
static const codejob_t job_cam_new = {
    "camera module (CAMERA .code)", { 0x0004013020001602ULL, 0x0004013000001602ULL },
    CAMCODE, "sdmc:/ios3ds/cam.code.tmp", "sdmc:/ios3ds/camcode-status.txt", NULL,
    16u << 10, 4u << 20,
};

static bool fetch_code(app_t *a, const codejob_t *j)
{
    if (exists(j->dst) || (j->alt && exists(j->alt))) return true;
    job_status_path = j->status;
    int base_progress = a->busy_progress;
    set_busy(a, "Preparing ios3ds", j->what, a->busy_progress);

    nwmsrc_t s;
    Result ue = 0, r = -1;
    u64 tid = 0;
    char all[320] = "";
    for (int t = 0; t < 2 && j->tid[t]; t++) {
        tid = j->tid[t];
        nwm_arch[0] = (u32)tid; nwm_arch[1] = (u32)(tid >> 32); nwm_arch[2] = MEDIATYPE_NAND; nwm_arch[3] = 0;
        r = src_open(&s, &ue);
        size_t n = strlen(all);
        snprintf(all + n, sizeof(all) - n, "%s%08lx%08lx: %s", n ? " | " : "",
                 (unsigned long)(tid >> 32), (unsigned long)tid, nwm_tried);
        if (R_SUCCEEDED(r)) break;
    }
    if (R_FAILED(r)) {
        snprintf(a->busy_detail, sizeof a->busy_detail, "%s: cannot open it.", j->what);
        fw_status("cannot open %s: %s", j->what, all);
        draw_frame(a);
        return false;
    }
    u64 sz64 = 0;
    u8 *buf = NULL;
    const char *why = NULL;
    u32 got = 0;
    if (R_FAILED(r = src_size(&s, &sz64))) why = "size query failed";
    else if (sz64 < j->min || sz64 > j->max) why = "unexpected size";
    else if (!(buf = memalign(0x1000, (u32)sz64))) why = "out of memory";
    else {
        u32 sz = (u32)sz64;
        while (got < sz) {
            u32 n = 0, want = sz - got < CHUNK ? sz - got : CHUNK;
            if (R_FAILED(r = src_read(&s, got, buf + got, want, &n)) || n == 0) {
                why = "read failed";
                break;
            }
            got += n;
            snprintf(a->busy_detail, sizeof a->busy_detail, "%s: %lu / %lu KiB via %s",
                     j->what, (unsigned long)(got >> 10), (unsigned long)(sz >> 10),
                     s.pxi ? "FSPXI" : "FS");
            a->busy_progress = base_progress + (int)(got * 35 / sz);
            draw_frame(a);
        }
    }
    src_close(&s);

    if (!why) {
        FILE *f = fopen(j->tmp, "wb");
        if (!f) why = "cannot create the file";
        else {
            bool ok = fwrite(buf, 1, got, f) == got;
            ok = fclose(f) == 0 && ok;
            if (!ok) why = "SD write failed";
            else if (rename(j->tmp, j->dst) != 0) why = "rename failed";
        }
        if (why) remove(j->tmp);
    }
    if (buf) {
        memset(buf, 0, (u32)sz64);
        free(buf);
    }
    if (why) {
        fw_status("%s: %s (%08lX, %llu bytes)", j->what, why,
                  (unsigned long)r, (unsigned long long)sz64);
        return false;
    }
    fw_status("copied %s from %08lx%08lx (%lu bytes, via %s; %s)", j->what,
              (unsigned long)(tid >> 32), (unsigned long)tid, (unsigned long)got,
              s.pxi ? "FSPXI" : "FS", nwm_tried);
    return true;
}

/* ---- boot.firm swap --------------------------------------------------------- */
static void reboot(void)
{
    if (R_SUCCEEDED(ptmSysmInit())) {
        PTMSYSM_RebootAsync(0);
        ptmSysmExit();
    }
    APT_HardwareResetAsync();
}

static bool swap(void)
{
    FILE *f = fopen(FLAG, "w");
    if (!f) return false;
    fputs("swapped by " VERSION "\n", f);
    fclose(f);
    if (rename(BOOT, LUMA) != 0) {
        remove(FLAG);
        return false;
    }
    if (rename(SELF, BOOT) != 0) {
        rename(LUMA, BOOT);
        remove(FLAG);
        return false;
    }
    return true;
}

static bool restore(void)
{
    if (!exists(LUMA)) return false;
    if (exists(BOOT) && rename(BOOT, SELF) != 0) return false;
    if (rename(LUMA, BOOT) != 0) return false;
    remove(FLAG);
    return true;
}

/* ---- application state ------------------------------------------------------ */
static void rescan(app_t *a)
{
    slots_scan(&a->slots, BASE);
    if (a->sel < 0 || a->sel >= SLOT_COUNT) a->sel = 0;
    a->pending_luma = exists(LUMA);
    a->have_self = exists(SELF);
    a->have_boot = exists(BOOT);
    a->have_nwm = exists(NWMCODE) || exists(WIFIFW);
    a->have_cam = exists(CAMCODE);
    build_info(a);
}

static void do_restore(app_t *a)
{
    if (!a->pending_luma) {
        notice(a, "Nothing to restore: no %s", "ios3ds/luma.firm");
        return;
    }
    if (restore()) {
        notice(a, "Luma restored. Next boot is Luma.");
    } else {
        notice(a, "Restore FAILED. Rename ios3ds/luma.firm to boot.firm on a PC.");
    }
    rescan(a);
}

static void do_launch(app_t *a)
{
    if (a->pending_luma) {
        notice(a, "Restore Luma first (Y or the Luma tile).");
        return;
    }
    if (!a->have_self || !a->have_boot) {
        notice(a, "Missing %s", !a->have_self ? "ios3ds/ios3ds.firm" : "boot.firm");
        return;
    }
    if (!a->slots.slot[a->sel].present) {
        notice(a, "Slot \"%s\" is empty.", a->slots.slot[a->sel].label);
        return;
    }
    char err[128];
    if (!slots_select(&a->slots, a->sel, err, sizeof err)) {
        notice(a, "Cannot select slot: %s", err);
        return;
    }
    a->busy_progress = 3;
    set_busy(a, "Preparing ios3ds", "Reading the console's Wi-Fi firmware...", 3);
    bool n3ds = false;
    APT_CheckNew3DS(&n3ds);
    bool ok1 = fetch_code(a, &job_nwm);
    a->busy_progress = 55;
    set_busy(a, "Preparing ios3ds", "Reading the camera module...", 55);
    bool ok2 = fetch_code(a, n3ds ? &job_cam_new : &job_cam_old);
    (void)ok1; (void)ok2;

    a->busy_progress = 92;
    set_busy(a, "Preparing ios3ds", "Swapping boot.firm...", 92);
    if (!swap()) {
        a->busy = false;
        notice(a, "Swap failed, nothing changed.");
        return;
    }
    a->busy_progress = 100;
    set_busy(a, "Starting iOS", "The 3DS reboots into ios3ds now.", 100);
    svcSleepThread(700000000LL);
    reboot();
    a->busy = false;
}

static void do_update_check(app_t *a)
{
    if (a->upd.state == LAUNCHER_UPDATE_CHECKING) return;
    a->upd.state = LAUNCHER_UPDATE_CHECKING;
    snprintf(a->upd.detail, sizeof a->upd.detail, "Contacting GitHub...");
    draw_frame(a);
    update_check(&a->upd);
    draw_frame(a);
}

static void do_update_download(app_t *a)
{
    bool can = a->upd.state == LAUNCHER_UPDATE_AVAILABLE && a->upd.release_channel &&
               a->upd.asset_url[0];
    if (!can) {
        notice(a, "No downloadable release zip.");
        return;
    }
    a->upd.state = LAUNCHER_UPDATE_DOWNLOADING;
    snprintf(a->upd.detail, sizeof a->upd.detail, "Downloading the release zip...");
    draw_frame(a);
    update_download(&a->upd);
    draw_frame(a);
}

static void open_update(app_t *a)
{
    a->page = PAGE_UPDATE;
    if (a->upd.state == LAUNCHER_UPDATE_IDLE) do_update_check(a);
}

/* ---- input ------------------------------------------------------------------ */
static void select_home(app_t *a, int i)
{
    if (i < 4) {
        if (i == a->sel) {
            do_launch(a);
            return;
        }
        if (!a->slots.slot[i].present) {
            if (i == 0) notice(a, "Main rootfs.hfs is missing.");
            else notice(a, "Slot %s is empty. Put ios3ds/rootfs-%d.hfs or ios3ds/slots/%d/ on the card.",
                        a->slots.slot[i].label, i + 1, i);
            a->sel = i;
            return;
        }
        a->sel = i;
        notice(a, "Selected %s. Tap again or press Launch.", a->slots.slot[i].label);
        return;
    }
    switch (i) {
    case 4: open_update(a); break;
    case 5:
        build_info(a);
        a->info_scroll = 0;
        a->page = PAGE_INFO;
        break;
    case 6: a->exit_requested = true; break;
    default:
        if (a->pending_luma) do_restore(a);
        else {
            rescan(a);
            notice(a, "Card rescanned: %d extra rootfs found.",
                   (a->slots.slot[1].present + a->slots.slot[2].present + a->slots.slot[3].present));
        }
        break;
    }
}

static void tap_home(app_t *a, int x, int y)
{
    if (x >= 48 && x < 272 && y >= 204 && y < 230) {
        do_launch(a);
        return;
    }
    for (int i = 0; i < 8; i++) {
        int tx, ty;
        tile_rect(i, &tx, &ty);
        if (x >= tx && x < tx + 76 && y >= ty && y < ty + 62) {
            select_home(a, i);
            return;
        }
    }
}

static void tap_page(app_t *a, int x, int y)
{
    if (back_rect(x, y)) {
        a->page = PAGE_HOME;
        return;
    }
    if (a->page == PAGE_UPDATE) {
        if (y >= 190 && y < 216) {
            if (x >= 10 && x < 156) do_update_check(a);
            else if (x >= 164 && x < 310) do_update_download(a);
        }
        return;
    }
    if (a->page == PAGE_INFO) {
        if (x >= 292 && x < 314 && y >= 202 && y < 222) a->info_scroll--;
        if (x >= 292 && x < 314 && y >= 222 && y < 240) a->info_scroll++;
    }
}

static void touch_release(app_t *a, int x, int y)
{
    if (a->page == PAGE_HOME) tap_home(a, x, y);
    else tap_page(a, x, y);
}

static void handle_touch(app_t *a, u32 down, u32 held, u32 up)
{
    touchPosition t;
    hidTouchRead(&t);
    if (down & KEY_TOUCH) {
        a->touching = true;
        a->touch_x = t.px;
        a->touch_y = t.py;
        a->touch_y0 = t.py;
        a->touch_swiped = false;
        a->press_back = back_rect(t.px, t.py) && a->page != PAGE_HOME;
        a->press_launch = t.px >= 48 && t.px < 272 && t.py >= 204 && t.py < 230 &&
                          a->page == PAGE_HOME;
        a->press_check = a->page == PAGE_UPDATE && t.px >= 10 && t.px < 156 && t.py >= 190 && t.py < 216;
        a->press_download = a->page == PAGE_UPDATE && t.px >= 164 && t.px < 310 && t.py >= 190 && t.py < 216;
    }
    if (held & KEY_TOUCH) {
        a->touch_x = t.px;
        a->touch_y = t.py;
        if (abs(a->touch_y - a->touch_y0) > 18) a->touch_swiped = true;
    }
    if (up & KEY_TOUCH) {
        a->press_back = a->press_launch = a->press_check = a->press_download = false;
        if (!a->touching) return;
        a->touching = false;
        int dy = a->touch_y - a->touch_y0;
        if (a->page == PAGE_INFO && abs(dy) > 18) {
            a->info_scroll += dy < 0 ? 1 : -1;
            a->info_scroll = clampi(a->info_scroll, 0,
                                    info_count > 13 ? info_count - 13 : 0);
            return;
        }
        if (a->page == PAGE_UPDATE && abs(dy) > 18) return;
        touch_release(a, a->touch_x, a->touch_y);
    }
}

/* ---- main ------------------------------------------------------------------- */
int main(int argc, char **argv)
{
    (void)argc; (void)argv;

    gfxInitDefault();
    gfxSetDoubleBuffering(GFX_TOP, true);
    gfxSetDoubleBuffering(GFX_BOTTOM, true);
    gfxSet3D(false);
    if (R_SUCCEEDED(ptmuInit())) {
        u8 lv = 4;
        PTMU_GetBatteryLevel(&lv);
        app.battery = lv;
        ptmuExit();
    } else {
        app.battery = 4;
    }

    app.page = PAGE_HOME;
    app.sel = 0;
    app.battery = 4;
    update_init(&app.upd);
    rescan(&app);
    app.sel = app.slots.active;
    if (app.sel < 0 || app.sel >= SLOT_COUNT) app.sel = 0;
    build_info(&app);

    while (aptMainLoop() && !app.exit_requested) {
        hidScanInput();
        u32 down = hidKeysDown();
        u32 held = hidKeysHeld();
        u32 up = hidKeysUp();

        if (down & KEY_START) break;
        if (down & KEY_B) {
            if (app.page != PAGE_HOME) app.page = PAGE_HOME;
        }
        if (down & KEY_Y) do_restore(&app);
        if (down & KEY_X && app.page == PAGE_HOME) {
            rescan(&app);
            notice(&app, "Card rescanned.");
        }
        if (down & KEY_SELECT) {
            build_info(&app);
            app.info_scroll = 0;
            app.page = PAGE_INFO;
        }
        if (down & KEY_R) open_update(&app);
        if (down & KEY_L && app.page != PAGE_HOME) app.page = PAGE_HOME;
        if (down & KEY_A) {
            if (app.page == PAGE_HOME) do_launch(&app);
            else if (app.page == PAGE_UPDATE) do_update_check(&app);
        }
        if (down & KEY_DLEFT && app.page == PAGE_HOME && app.sel > 0) app.sel--;
        if (down & KEY_DRIGHT && app.page == PAGE_HOME && app.sel < SLOT_COUNT - 1) app.sel++;
        if (app.page == PAGE_INFO) {
            if (down & KEY_DUP) app.info_scroll--;
            if (down & KEY_DDOWN) app.info_scroll++;
            app.info_scroll = clampi(app.info_scroll, 0,
                                     info_count > 13 ? info_count - 13 : 0);
        }
        handle_touch(&app, down, held, up);
        draw_frame(&app);
    }

    gfxExit();
    return 0;
}
