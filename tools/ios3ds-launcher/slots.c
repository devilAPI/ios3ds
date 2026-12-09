/*
 * Multi-boot slot handling.  SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "slots.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define CFG_MAX (32u << 10)

static void setstr(char *dst, size_t n, const char *src)
{
    if (!n) return;
    if (!src) src = "";
    size_t l = strlen(src);
    if (l >= n) l = n - 1;
    memcpy(dst, src, l);
    dst[l] = 0;
}

static bool exists(const char *p)
{
    struct stat st;
    return p && *p && stat(p, &st) == 0;
}

static char *read_text(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long n = ftell(f);
    if (n < 0 || n > (long)CFG_MAX) { fclose(f); return NULL; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    char *buf = malloc((size_t)n + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    buf[got] = 0;
    return buf;
}

static bool write_bytes(const char *path, const char *data, size_t len)
{
    char tmp[300];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, len, f) == len;
    ok = fclose(f) == 0 && ok;
    if (!ok) { remove(tmp); return false; }
    remove(path);
    if (rename(tmp, path) != 0) { remove(tmp); return false; }
    return true;
}

static bool copy_bytes(const char *from, const char *to)
{
    char *data = read_text(from);
    if (!data) return false;
    size_t n = strlen(data);
    bool ok = write_bytes(to, data, n);
    free(data);
    return ok;
}

static const char *skip_space(const char *p)
{
    while (*p == ' ' || *p == '\t') p++;
    return p;
}

static bool is_path_key(const char *line)
{
    const char *p = skip_space(line);
    static const char *keys[] = { "kernel=", "devtree=", "shim=", "rootfs=", "load=" };
    for (unsigned i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
        if (!strncmp(p, keys[i], strlen(keys[i]))) return true;
    return false;
}

static size_t replace_all(char *dst, size_t outlen, const char *src,
                          const char *from, const char *to)
{
    size_t o = 0, fl = strlen(from), tl = strlen(to);
    const char *p = src;
    while (*p) {
        if (!strncmp(p, from, fl)) {
            if (o + tl >= outlen) break;
            memcpy(dst + o, to, tl);
            o += tl;
            p += fl;
        } else {
            if (o + 1 >= outlen) break;
            dst[o++] = *p++;
        }
    }
    dst[o] = 0;
    return o;
}

bool slot_cfg_rewrite(const char *text, const char *slot_dir,
                      char *out, size_t outlen)
{
    const char *from = "0:/ios3ds/";
    char to[300];
    size_t dl = strlen(slot_dir);
    if (dl && slot_dir[dl - 1] == '/') {
        setstr(to, sizeof to, slot_dir);
    } else {
        snprintf(to, sizeof to, "%.*s/", (int)(sizeof to - 2), slot_dir);
    }
    size_t o = 0;
    const char *p = text ? text : "";
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        char line[1024];
        if (len >= sizeof line) len = sizeof line - 1;
        memcpy(line, p, len);
        line[len] = 0;
        char *cr = strchr(line, '\r');
        if (cr) *cr = 0;

        char out_line[1200];
        if (is_path_key(line) && strstr(line, from) && !strstr(line, "0:/ios3ds/slots/"))
            replace_all(out_line, sizeof out_line, line, from, to);
        else
            setstr(out_line, sizeof out_line, line);

        size_t l = strlen(out_line);
        if (o + l + 1 >= outlen) return false;
        memcpy(out + o, out_line, l);
        o += l;
        out[o++] = '\n';
        p = nl ? nl + 1 : p + len;
    }
    out[o] = 0;
    return true;
}

bool slot_cfg_rootfs(const char *text, const char *rootfs,
                     char *out, size_t outlen)
{
    size_t o = 0;
    bool done = false;
    const char *p = text ? text : "";
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        char line[1024];
        if (len >= sizeof line) len = sizeof line - 1;
        memcpy(line, p, len);
        line[len] = 0;
        char *cr = strchr(line, '\r');
        if (cr) *cr = 0;
        if (!strncmp(skip_space(line), "rootfs=", 7)) {
            int n = snprintf(out + o, outlen > o ? outlen - o : 0,
                             "rootfs=%s\n", rootfs);
            if (n < 0 || (size_t)n >= outlen - o) return false;
            o += (size_t)n;
            done = true;
        } else {
            size_t l = strlen(line);
            if (o + l + 1 >= outlen) return false;
            memcpy(out + o, line, l);
            o += l;
            out[o++] = '\n';
        }
        p = nl ? nl + 1 : p + len;
    }
    if (!done) {
        int n = snprintf(out + o, outlen > o ? outlen - o : 0,
                         "rootfs=%s\n", rootfs);
        if (n < 0 || (size_t)n >= outlen - o) return false;
        o += (size_t)n;
    }
    out[o] = 0;
    return true;
}

static void read_label(char *dst, size_t n, const char *dir, int number)
{
    char path[300];
    snprintf(path, sizeof path, "%s/name.txt", dir);
    FILE *f = fopen(path, "r");
    if (f) {
        char line[80];
        if (fgets(line, sizeof line, f)) {
            fclose(f);
            line[strcspn(line, "\r\n")] = 0;
            const char *p = skip_space(line);
            if (*p) { setstr(dst, n, p); return; }
        } else {
            fclose(f);
        }
    }
    snprintf(dst, n, "Rootfs %d", number + 1);
}

static void read_ios_label(char *dst, size_t n, const char *cfg, int number)
{
    char *txt = read_text(cfg);
    if (txt) {
        char *p = txt;
        while (*p) {
            char *nl = strchr(p, '\n');
            if (nl) *nl = 0;
            char *cr = strchr(p, '\r');
            if (cr) *cr = 0;
            const char *q = skip_space(p);
            if (!strncmp(q, "ios=", 4) && q[4]) {
                snprintf(dst, n, "iOS %s (slot %d)", q + 4, number);
                free(txt);
                return;
            }
            p = nl ? nl + 1 : p + strlen(p);
        }
        free(txt);
    }
    snprintf(dst, n, "Rootfs %d", number + 1);
}

static int read_active(const char *base)
{
    char path[300];
    snprintf(path, sizeof path, "%s/active-slot.txt", base);
    char *txt = read_text(path);
    if (!txt) return SLOT_MAIN;
    int v = atoi(txt);
    free(txt);
    return (v >= 0 && v < SLOT_COUNT) ? v : SLOT_MAIN;
}

int slots_active(const launcher_slots_t *s)
{
    return s ? read_active(s->base) : SLOT_MAIN;
}

void slots_scan(launcher_slots_t *s, const char *base)
{
    memset(s, 0, sizeof *s);
    setstr(s->base, sizeof s->base, base);

    /* main 4.2.1 install */
    snprintf(s->slot[0].cfg, sizeof s->slot[0].cfg, "%s/boot.cfg", base);
    snprintf(s->slot[0].rootfs, sizeof s->slot[0].rootfs, "%s/rootfs.hfs", base);
    s->slot[0].present = exists(s->slot[0].rootfs);
    s->slot[0].full = exists(s->slot[0].cfg);
    setstr(s->slot[0].label, sizeof s->slot[0].label, "iOS 4.2.1");

    for (int i = 0; i < SLOT_ALT_COUNT; i++) {
        int number = i + 2;              /* UI: Rootfs 2, 3, 4 */
        launcher_slot_t *sl = &s->slot[i + 1];
        snprintf(sl->dir, sizeof sl->dir, "%s/slots/%d", base, i + 1);
        snprintf(sl->cfg, sizeof sl->cfg, "%s/boot.cfg", sl->dir);
        snprintf(sl->rootfs, sizeof sl->rootfs, "%s/rootfs.hfs", sl->dir);
        if (exists(sl->rootfs)) {
            sl->present = true;
            sl->full = exists(sl->cfg);
            read_label(sl->label, sizeof sl->label, sl->dir, number);
            if (sl->full) {
                char ios_label[48];
                read_ios_label(ios_label, sizeof ios_label, sl->cfg, number);
                if (strncmp(sl->label, "Rootfs", 6) == 0)
                    setstr(sl->label, sizeof sl->label, ios_label);
            }
        } else {
            /* rootfs-only alternative: ios3ds/rootfs-2.hfs ... */
            snprintf(sl->rootfs, sizeof sl->rootfs, "%s/rootfs-%d.hfs", base, number);
            if (exists(sl->rootfs)) {
                sl->present = true;
                sl->full = false;
                snprintf(sl->label, sizeof sl->label, "Rootfs %d", number);
            } else {
                snprintf(sl->label, sizeof sl->label, "Rootfs %d", number);
            }
        }
    }
    s->active = read_active(base);
}

bool slots_select(launcher_slots_t *s, int slot, char *err, size_t errlen)
{
    if (err && errlen) err[0] = 0;
    if (!s || slot < 0 || slot >= SLOT_COUNT) {
        if (err) snprintf(err, errlen, "invalid slot");
        return false;
    }

    char maincfg[300], bootcfg[300], active[300];
    snprintf(maincfg, sizeof maincfg, "%s/boot.cfg.main", s->base);
    snprintf(bootcfg, sizeof bootcfg, "%s/boot.cfg", s->base);
    snprintf(active, sizeof active, "%s/active-slot.txt", s->base);

    if (slot == SLOT_MAIN) {
        if (!s->slot[0].present) {
            if (err) snprintf(err, errlen, "main rootfs.hfs is missing");
            return false;
        }
        if (exists(maincfg)) {
            if (!copy_bytes(maincfg, bootcfg)) {
                if (err) snprintf(err, errlen, "cannot restore boot.cfg.main");
                return false;
            }
        } else {
            char *cur = read_text(bootcfg);
            bool slotcfg = cur && strstr(cur, "0:/ios3ds/slots/");
            free(cur);
            if (slotcfg || s->active != SLOT_MAIN) {
                if (err) snprintf(err, errlen, "boot.cfg.main is missing");
                return false;
            }
        }
        if (!write_bytes(active, "0\n", 2)) {
            if (err) snprintf(err, errlen, "cannot write active-slot.txt");
            return false;
        }
        s->active = SLOT_MAIN;
        return true;
    }

    launcher_slot_t *sl = &s->slot[slot];
    if (!sl->present) {
        if (err) snprintf(err, errlen, "slot %d is empty", slot + 1);
        return false;
    }

    char *cur = read_text(bootcfg);
    if (!cur) {
        if (err) snprintf(err, errlen, "ios3ds/boot.cfg is missing");
        return false;
    }

    /* Save the untouched main configuration before the first switch.
       When main is active we always refresh it, so reinstalling 4.2.1 is
       picked up; once another slot is active the saved copy is kept. */
    if (s->active == SLOT_MAIN || !exists(maincfg)) {
        if (!strstr(cur, "0:/ios3ds/slots/")) {
            if (!write_bytes(maincfg, cur, strlen(cur))) {
                free(cur);
                if (err) snprintf(err, errlen, "cannot save boot.cfg.main");
                return false;
            }
        } else if (!exists(maincfg)) {
            free(cur);
            if (err) snprintf(err, errlen,
                              "boot.cfg points to a slot but boot.cfg.main is missing");
            return false;
        }
    }

    char *basecfg = NULL;
    char *out = malloc(CFG_MAX);
    if (!out) { free(cur); if (err) snprintf(err, errlen, "out of memory"); return false; }
    bool ok = false;

    if (sl->full) {
        basecfg = read_text(sl->cfg);
        if (!basecfg) {
            if (err) snprintf(err, errlen, "cannot read the slot's boot.cfg");
            goto out;
        }
        ok = slot_cfg_rewrite(basecfg, sl->dir, out, CFG_MAX);
    } else {
        basecfg = read_text(maincfg);
        if (!basecfg) {
            if (s->active == SLOT_MAIN) basecfg = read_text(bootcfg);
            if (!basecfg) {
                if (err) snprintf(err, errlen, "boot.cfg.main is missing");
                goto out;
            }
        }
        ok = slot_cfg_rootfs(basecfg, sl->rootfs, out, CFG_MAX);
    }
    if (!ok) {
        if (err) snprintf(err, errlen, "boot.cfg is too large");
        goto out;
    }
    if (!write_bytes(bootcfg, out, strlen(out))) {
        if (err) snprintf(err, errlen, "cannot write ios3ds/boot.cfg");
        ok = false;
        goto out;
    }
    char act[16];
    int n = snprintf(act, sizeof act, "%d\n", slot);
    if (!write_bytes(active, act, (size_t)n)) {
        if (err) snprintf(err, errlen, "cannot write active-slot.txt");
        ok = false;
        goto out;
    }
    s->active = slot;
    ok = true;

out:
    free(basecfg);
    free(cur);
    free(out);
    return ok;
}
