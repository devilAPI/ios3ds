/*
 * Updater for the ios3ds launcher.
 *
 * Release builds (CHANNEL=release) ask GitHub for the newest release and
 * compare its tag with the tag this build was made from.  main builds ask for
 * the newest commit on main and compare its SHA with the commit this build
 * was made from.
 *
 * The 3DS's root store is old, so an SSL failure is retried once with server
 * verification disabled (the body is still fetched over TLS).  An SD file
 * sdmc:/ios3ds/update-url.txt can override the endpoint:
 *
 *   release=https://example.invalid/latest.json
 *   main=https://example.invalid/commit.json
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>

typedef enum {
    LAUNCHER_UPDATE_IDLE = 0,
    LAUNCHER_UPDATE_CHECKING,
    LAUNCHER_UPDATE_CURRENT,
    LAUNCHER_UPDATE_AVAILABLE,
    LAUNCHER_UPDATE_ERROR,
    LAUNCHER_UPDATE_DOWNLOADING,
    LAUNCHER_UPDATE_DOWNLOADED
} launcher_update_state_t;

typedef struct {
    int state;
    bool release_channel;
    char channel[16];
    char current[96];
    char latest[96];
    char detail[192];
    char url[384];
    char asset_url[384];
    char asset_name[128];
    char saved[256];
} launcher_update_t;

void update_init(launcher_update_t *u);
void update_check(launcher_update_t *u);          /* blocking network call */
bool update_download(launcher_update_t *u);       /* blocking, release only */
const char *update_state_name(const launcher_update_t *u);
