/*
 * Multi-boot support for the ios3ds launcher.
 *
 * 4.2.1 stays the main install in sdmc:/ios3ds/.  Up to three optional
 * root filesystems can live next to it:
 *
 *   full slot:   sdmc:/ios3ds/slots/<1..3>/boot.cfg + kernel.bin + ...
 *   rootfs only: sdmc:/ios3ds/rootfs-2.hfs (slot 1), rootfs-3.hfs, rootfs-4.hfs
 *
 * A full slot is a second ios3ds build (the same files mkboot.py writes);
 * selecting it copies that boot.cfg to sdmc:/ios3ds/boot.cfg with the
 * "0:/ios3ds/" paths rewritten to "0:/ios3ds/slots/N/".  A rootfs-only slot
 * keeps the main kernel and only changes the rootfs= line, which is useful
 * for alternative 4.2.1 disks.
 *
 * The main boot.cfg is saved as boot.cfg.main before the first switch so
 * selecting "4.2.1 main" always restores the untouched configuration.
 *
 * This file deliberately uses only stdio/stdlib so it can be host-tested;
 * the 3DS-specific paths are passed in by the caller.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>

#define SLOT_MAIN 0
#define SLOT_ALT_COUNT 3
#define SLOT_COUNT (SLOT_ALT_COUNT + 1)

typedef struct {
    bool present;
    bool full;                  /* has its own boot.cfg */
    char label[48];
    char dir[256];              /* sdmc:/ios3ds/slots/N (or "" for rootfs-only) */
    char cfg[256];
    char rootfs[256];
} launcher_slot_t;

typedef struct {
    char base[256];             /* sdmc:/ios3ds */
    launcher_slot_t slot[SLOT_COUNT];
    int active;
} launcher_slots_t;

/* Scan base (e.g. "sdmc:/ios3ds").  Never fails; absent slots are !present. */
void slots_scan(launcher_slots_t *s, const char *base);

/* Read active-slot.txt; 0 if missing or invalid. */
int slots_active(const launcher_slots_t *s);

/* Select slot 0..3.  On success the canonical boot.cfg points at it.
   On failure returns false and fills err (e.g. "slot is empty"). */
bool slots_select(launcher_slots_t *s, int slot, char *err, size_t errlen);

/* Helpers exposed for the host test. */
bool slot_cfg_rewrite(const char *text, const char *slot_dir,
                      char *out, size_t outlen);
bool slot_cfg_rootfs(const char *text, const char *rootfs,
                     char *out, size_t outlen);
