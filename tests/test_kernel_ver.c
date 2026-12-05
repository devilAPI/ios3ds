/* Host tests for the kernel version scan (boot/common/kernel_ver.h).
 *
 * Issue #1: the loader prints XNU's own version string so a log.txt cannot be
 * mistaken for another iOS build. SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "kernel_ver.h"

#define IMG 4096
static unsigned char img[IMG];
static char out[KERNEL_VER_MAX + 1];

static void fill(unsigned char c)
{
    memset(img, c, sizeof img);
}

int main(void)
{
    static const char v421[] =
        "Darwin Kernel Version 10.4.0: Wed Oct 20 20:06:26 PDT 2010; "
        "root:xnu-1504.58.28~3/RELEASE_ARM_S5L8720X";
    static const char v221[] = "Darwin Kernel Version 9.4.1: Fri Dec 12 20:11:11 PST 2008";

    /* An unaligned hit in a noisy image is found and copied exactly. */
    fill(0xAA);
    memcpy(img + 1001, v421, sizeof v421);
    assert(kernel_version_string(img, sizeof img, out, sizeof out) == out);
    assert(strcmp(out, v421) == 0);

    /* Newline / non-printable terminates the copied string. */
    fill(0);
    memcpy(img + 64, v221, sizeof v221);
    img[64 + sizeof v221] = '\n';
    assert(kernel_version_string(img, sizeof img, out, sizeof out) == out);
    assert(strcmp(out, v221) == 0);

    /* A truncated image (no NUL) still returns the printable prefix. */
    fill(0x20);
    memcpy(img, v221, sizeof v221);
    assert(kernel_version_string(img, (unsigned)sizeof v221, out, sizeof out) == out);
    assert(strcmp(out, v221) == 0);

    /* Small destination: NUL-terminated truncation, never overrun. */
    fill(0);
    memcpy(img + 7, v421, sizeof v421);
    assert(kernel_version_string(img, sizeof img, out, 20) == out);
    assert(strlen(out) == 19);
    assert(memcmp(out, v421, 19) == 0);

    /* Near misses and an empty image are rejected. */
    fill(0xAA);
    memcpy(img + 400, "Darwin Kernel VersioX 10.4.0", 28);
    assert(kernel_version_string(img, sizeof img, out, sizeof out) == 0);
    fill(0);
    assert(kernel_version_string(img, sizeof img, out, sizeof out) == 0);
    assert(kernel_version_string(NULL, sizeof img, out, sizeof out) == 0);
    assert(kernel_version_string(img, sizeof img, out, 1) == 0);

    printf("test_kernel_ver: PASS\n");
    return 0;
}
