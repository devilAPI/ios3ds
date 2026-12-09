/*
 * Host test for the launcher's multi-boot boot.cfg handling.
 *   cc -std=gnu11 -I tools/ios3ds-launcher tests/test_launcher_slots.c \
 *      tools/ios3ds-launcher/slots.c -o build/test_launcher_slots
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "slots.h"

static void write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    assert(f);
    if (text) fputs(text, f);
    fclose(f);
}

static char *read_file(const char *path)
{
    FILE *f = fopen(path, "r");
    assert(f);
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = calloc(1, (size_t)n + 1);
    assert(b);
    assert(fread(b, 1, (size_t)n, f) == (size_t)n);
    fclose(f);
    return b;
}

static bool has(const char *hay, const char *needle) { return strstr(hay, needle) != NULL; }

int main(void)
{
    char tmpl[] = "/tmp/ios3ds-slot-test-XXXXXX";
    char *root = mkdtemp(tmpl);
    assert(root);
    char base[256], p[300];
    snprintf(base, sizeof base, "%s/ios3ds", root);
    mkdir(base, 0777);

    const char *main_cfg =
        "# main config\r\n"
        "kernel=0:/ios3ds/kernel.bin\r\n"
        "devtree=0:/ios3ds/devtree.bin\r\n"
        "load=0:/ios3ds/fakeio.bin,0x1234\r\n"
        "rootfs=0:/ios3ds/rootfs.hfs\r\n"
        "ios=4.2.1\r\n";
    snprintf(p, sizeof p, "%s/boot.cfg", base); write_file(p, main_cfg);
    snprintf(p, sizeof p, "%s/rootfs.hfs", base); write_file(p, "main");

    /* full slot 1 */
    snprintf(p, sizeof p, "%s/slots", base); mkdir(p, 0777);
    snprintf(p, sizeof p, "%s/slots/1", base); mkdir(p, 0777);
    snprintf(p, sizeof p, "%s/slots/1/rootfs.hfs", base); write_file(p, "alt1");
    snprintf(p, sizeof p, "%s/slots/1/boot.cfg", base);
    write_file(p,
        "kernel=0:/ios3ds/kernel.bin\n"
        "devtree=0:/ios3ds/devtree.bin\n"
        "rootfs=0:/ios3ds/rootfs.hfs\n"
        "ios=4.1\n");
    snprintf(p, sizeof p, "%s/slots/1/name.txt", base); write_file(p, "iOS 4.1 test\n");

    /* flat rootfs for slot 2 */
    snprintf(p, sizeof p, "%s/rootfs-3.hfs", base); write_file(p, "alt2");

    launcher_slots_t s;
    slots_scan(&s, base);
    assert(s.slot[0].present && s.slot[0].full);
    assert(s.slot[1].present && s.slot[1].full);
    assert(s.slot[2].present && !s.slot[2].full);
    assert(!s.slot[3].present);
    assert(strstr(s.slot[1].label, "iOS 4.1") != NULL);
    assert(strstr(s.slot[2].label, "Rootfs 3") != NULL);
    assert(s.active == 0);

    char err[128];
    assert(slots_select(&s, 1, err, sizeof err));
    snprintf(p, sizeof p, "%s/boot.cfg", base);
    char *cfg = read_file(p);
    char exp[400];
    snprintf(exp, sizeof exp, "kernel=%s/slots/1/kernel.bin", base);
    assert(has(cfg, exp));
    snprintf(exp, sizeof exp, "rootfs=%s/slots/1/rootfs.hfs", base);
    assert(has(cfg, exp));
    assert(has(cfg, "ios=4.1"));
    free(cfg);
    snprintf(p, sizeof p, "%s/boot.cfg.main", base);
    cfg = read_file(p);
    assert(has(cfg, "rootfs=0:/ios3ds/rootfs.hfs"));
    free(cfg);
    snprintf(p, sizeof p, "%s/active-slot.txt", base);
    cfg = read_file(p);
    assert(!strcmp(cfg, "1\n"));
    free(cfg);

    assert(slots_select(&s, 2, err, sizeof err));
    snprintf(p, sizeof p, "%s/boot.cfg", base);
    cfg = read_file(p);
    snprintf(exp, sizeof exp, "rootfs=%s/rootfs-3.hfs", base);
    assert(has(cfg, exp));
    assert(has(cfg, "kernel=0:/ios3ds/kernel.bin"));
    free(cfg);

    assert(slots_select(&s, 0, err, sizeof err));
    snprintf(p, sizeof p, "%s/boot.cfg", base);
    cfg = read_file(p);
    assert(!strcmp(cfg, main_cfg) || (has(cfg, "rootfs=0:/ios3ds/rootfs.hfs") &&
                                      has(cfg, "kernel=0:/ios3ds/kernel.bin")));
    free(cfg);

    assert(!slots_select(&s, 3, err, sizeof err));
    assert(strstr(err, "empty") != NULL);

    /* direct rewrite helpers */
    char out[2048];
    assert(slot_cfg_rewrite("rootfs=0:/ios3ds/rootfs.hfs\n",
                            "0:/ios3ds/slots/2", out, sizeof out));
    assert(!strcmp(out, "rootfs=0:/ios3ds/slots/2/rootfs.hfs\n"));
    assert(slot_cfg_rootfs("kernel=a\nrootfs=old\n", "0:/x.hfs", out, sizeof out));
    assert(has(out, "rootfs=0:/x.hfs") && has(out, "kernel=a"));

    char cmd[400];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
    (void)system(cmd);
    puts("test_launcher_slots: PASS");
    return 0;
}
