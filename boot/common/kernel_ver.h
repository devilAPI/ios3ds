/* XNU's own version string from a flat kernel image (boot/arm9 loader).
 *
 * Issue #1: a tester reported "iOS 2.2.1 has no graphics" but attached two
 * 4.2.1 boots, so the report could not be checked. The loader now prints the
 * string XNU carries inside kernel.bin, which makes log.txt self-identifying:
 * iPhone OS 2.2.1 starts with "Darwin Kernel Version 9.4.1", iOS 4.2.1 with
 * "Darwin Kernel Version 10.4.0 ... xnu-1504.58.28". The scan is also built by
 * the host test (tests/test_kernel_ver.c), so it is not only exercised on the
 * console.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#define KERNEL_VER_NEEDLE "Darwin Kernel Version "
#define KERNEL_VER_MAX    127u      /* longest string copied, without the NUL */

/* memcmp() without pulling in string.h in the freestanding ARM9 build. */
static inline int kernel_ver_match_(const unsigned char *p, const char *s, unsigned n)
{
    for (unsigned i = 0; i < n; i++)
        if (p[i] != (unsigned char)s[i]) return 0;
    return 1;
}

/* Copy the first printable "Darwin Kernel Version ..." string into out,
 * stopping at NUL, CR/LF or a non-printable byte. Returns out, or 0 when the
 * image has no version string (or out is too small). */
static inline const char *kernel_version_string(const unsigned char *img, unsigned len,
                                                char *out, unsigned outsz)
{
    static const char needle[] = KERNEL_VER_NEEDLE;
    const unsigned nlen = (unsigned)sizeof(needle) - 1;
    if (!img || !out || outsz < 2 || len < nlen) return 0;
    for (unsigned i = 0; i + nlen <= len; i++) {
        if (img[i] != (unsigned char)'D') continue;
        if (!kernel_ver_match_(img + i, needle, nlen)) continue;
        unsigned n = 0;
        while (n < outsz - 1 && i + n < len) {
            unsigned char c = img[i + n];
            if (c == 0 || c == '\n' || c == '\r') break;
            if (c < 0x20 || c >= 0x7f) break;
            out[n++] = (char)c;
        }
        out[n] = 0;
        return n ? out : 0;
    }
    return 0;
}
