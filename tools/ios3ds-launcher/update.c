/*
 * Updater implementation.  SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "update.h"

#include <3ds.h>
#include <3ds/services/sslc.h>

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#ifndef IOS3DS_LAUNCHER_CHANNEL
#define IOS3DS_LAUNCHER_CHANNEL "main"
#endif
#ifndef IOS3DS_LAUNCHER_VERSION
#define IOS3DS_LAUNCHER_VERSION "dev"
#endif
#ifndef IOS3DS_LAUNCHER_COMMIT
#define IOS3DS_LAUNCHER_COMMIT "unknown"
#endif

#define REPO "devilAPI/ios3ds"
#define RELEASE_URL "https://api.github.com/repos/" REPO "/releases?per_page=1"
#define MAIN_URL    "https://api.github.com/repos/" REPO "/commits/main"
#define BODY_MAX    (96u << 10)
#define DL_MAX      (96u << 20)

static void setstr(char *dst, size_t n, const char *src)
{
    if (!n) return;
    if (!src) src = "";
    size_t l = strlen(src);
    if (l >= n) l = n - 1;
    memcpy(dst, src, l);
    dst[l] = 0;
}

static const char *shorten(const char *s, char *out, size_t n)
{
    setstr(out, n, s);
    if (strlen(out) > 12) out[12] = 0;
    return out;
}

static bool same_version(const char *a, const char *b)
{
    if (!a || !b) return false;
    if (*a == 'v' || *a == 'V') a++;
    if (*b == 'v' || *b == 'V') b++;
    return strcmp(a, b) == 0;
}

static bool same_commit(const char *a, const char *b)
{
    if (!a || !b) return false;
    if (!strcmp(a, "unknown") || !strcmp(b, "unknown")) return false;
    size_t na = strlen(a), nb = strlen(b);
    if (na > nb) { const char *t = a; a = b; b = t; size_t tn = na; na = nb; nb = tn; }
    if (na < 7) return false;
    return strncasecmp(a, b, na) == 0;
}

static bool read_override(const char *channel, char *out, size_t n)
{
    FILE *f = fopen("sdmc:/ios3ds/update-url.txt", "r");
    if (!f) return false;
    char line[512];
    bool any = false;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == '#') continue;
        if (!strncmp(p, "release=", 8) || !strncmp(p, "main=", 5)) {
            char *eq = strchr(p, '=');
            const char *key = p;
            size_t kl = (size_t)(eq - p);
            if ((kl == 7 && !strncmp(key, "release", 7) && !strcmp(channel, "release")) ||
                (kl == 4 && !strncmp(key, "main", 4) && !strcmp(channel, "main"))) {
                setstr(out, n, eq + 1);
                any = true;
                break;
            }
        } else if (!strncmp(p, "https://", 8) || !strncmp(p, "http://", 7)) {
            setstr(out, n, p);
            any = true;
            break;
        }
    }
    fclose(f);
    return any && out[0];
}

void update_init(launcher_update_t *u)
{
    memset(u, 0, sizeof *u);
    u->state = LAUNCHER_UPDATE_IDLE;
    u->release_channel = !strcmp(IOS3DS_LAUNCHER_CHANNEL, "release") ||
                         !strcmp(IOS3DS_LAUNCHER_CHANNEL, "stable");
    setstr(u->channel, sizeof u->channel, u->release_channel ? "release" : "main");
    if (u->release_channel) {
        setstr(u->current, sizeof u->current, IOS3DS_LAUNCHER_VERSION);
        setstr(u->url, sizeof u->url, RELEASE_URL);
        if (!read_override(u->channel, u->url, sizeof u->url))
            setstr(u->url, sizeof u->url, RELEASE_URL);
    } else {
        shorten(IOS3DS_LAUNCHER_COMMIT, u->current, sizeof u->current);
        setstr(u->url, sizeof u->url, MAIN_URL);
        if (!read_override(u->channel, u->url, sizeof u->url))
            setstr(u->url, sizeof u->url, MAIN_URL);
    }
}

const char *update_state_name(const launcher_update_t *u)
{
    switch (u->state) {
    case LAUNCHER_UPDATE_IDLE: return "Not checked yet";
    case LAUNCHER_UPDATE_CHECKING: return "Checking...";
    case LAUNCHER_UPDATE_CURRENT: return "Up to date";
    case LAUNCHER_UPDATE_AVAILABLE: return "Update available";
    case LAUNCHER_UPDATE_ERROR: return "Check failed";
    case LAUNCHER_UPDATE_DOWNLOADING: return "Downloading...";
    case LAUNCHER_UPDATE_DOWNLOADED: return "Downloaded";
    default: return "?";
    }
}

/* ---- tiny JSON string lookup (enough for GitHub's stable API) ---------------- */
static const char *json_value(const char *json, const char *key)
{
    char pat[96];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = json ? strstr(json, pat) : NULL;
    if (!p) return NULL;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != ':') return NULL;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return *p == '"' ? p + 1 : NULL;
}

static bool json_string(const char *json, const char *key, char *out, size_t n)
{
    const char *p = json_value(json, key);
    if (!p) return false;
    size_t o = 0;
    while (*p && *p != '"') {
        unsigned char c = (unsigned char)*p++;
        if (c == '\\' && *p) {
            c = (unsigned char)*p++;
            switch (c) {
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'u': {
                /* ASCII-only UI: keep the low byte for U+0000..U+00FF,
                   otherwise a question mark.  GitHub tags/messages are
                   mostly ASCII; this is a label, not a parser. */
                unsigned v = 0;
                for (int i = 0; i < 4 && isxdigit((unsigned char)*p); i++, p++) {
                    char h = *p;
                    v = v * 16 + (unsigned)(isdigit((unsigned char)h) ? h - '0'
                                 : tolower((unsigned char)h) - 'a' + 10);
                }
                c = v <= 0xFF ? (unsigned char)v : '?';
                break;
            }
            default: break;
            }
        }
        if (o + 1 < n) out[o++] = (char)c;
    }
    out[o] = 0;
    return o > 0;
}

/* first browser_download_url ending in .zip */
static bool json_zip_url(const char *json, char *out, size_t n)
{
    const char *p = json;
    while ((p = json_value(p, "browser_download_url"))) {
        char url[384] = "";
        size_t o = 0;
        while (*p && *p != '"' && o + 1 < sizeof url) {
            if (*p == '\\' && p[1]) p++;
            url[o++] = *p++;
        }
        url[o] = 0;
        size_t l = strlen(url);
        if (l > 4 && !strcasecmp(url + l - 4, ".zip")) {
            setstr(out, n, url);
            return true;
        }
        p++;
    }
    return false;
}

static const char *base_name(const char *path, char *out, size_t n)
{
    const char *b = path;
    for (const char *p = path; *p; p++) if (*p == '/' || *p == '\\') b = p + 1;
    size_t o = 0;
    for (; *b && o + 1 < n; b++) {
        char c = *b;
        if (c == '?' || c == '#') break;
        out[o++] = (isalnum((unsigned char)c) || c == '.' || c == '-' || c == '_') ? c : '_';
    }
    out[o] = 0;
    return out;
}

/* ---- HTTP ------------------------------------------------------------------- */
static void set_err(char *err, size_t n, const char *fmt, ...)
{
    if (!err || !n) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, n, fmt, ap);
    va_end(ap);
}

static char *http_get_once(const char *url, size_t cap, bool noverify,
                           char *err, size_t errlen, bool *tls_failed)
{
    httpcContext ctx;
    Result r = httpcOpenContext(&ctx, HTTPC_METHOD_GET, url, 1);
    if (R_FAILED(r)) {
        set_err(err, errlen, "network open failed (%08lX)", (unsigned long)r);
        return NULL;
    }
    httpcSetKeepAlive(&ctx, HTTPC_KEEPALIVE_DISABLED);
    httpcAddRequestHeaderField(&ctx, "User-Agent", "ios3ds-launcher/2");
    httpcAddRequestHeaderField(&ctx, "Accept", "application/vnd.github+json");
    if (noverify) httpcSetSSLOpt(&ctx, SSLCOPT_DisableVerify);

    r = httpcBeginRequest(&ctx);
    if (R_FAILED(r)) {
        *tls_failed = true;
        httpcCancelConnection(&ctx);
        httpcCloseContext(&ctx);
        set_err(err, errlen, "TLS/HTTP start failed (%08lX)", (unsigned long)r);
        return NULL;
    }

    u32 status = 0;
    r = httpcGetResponseStatusCodeTimeout(&ctx, &status, 10000000000ULL);
    if (R_FAILED(r) || status != 200) {
        httpcCancelConnection(&ctx);
        httpcCloseContext(&ctx);
        if (R_FAILED(r))
            set_err(err, errlen, "status query failed (%08lX)", (unsigned long)r);
        else
            set_err(err, errlen, "GitHub returned HTTP %lu", (unsigned long)status);
        return NULL;
    }

    u32 content = 0;
    httpcGetDownloadSizeState(&ctx, NULL, &content);
    if (content > cap) {
        httpcCancelConnection(&ctx);
        httpcCloseContext(&ctx);
        set_err(err, errlen, "answer is too large (%lu bytes)", (unsigned long)content);
        return NULL;
    }

    char *body = malloc(cap + 1);
    if (!body) {
        httpcCancelConnection(&ctx);
        httpcCloseContext(&ctx);
        set_err(err, errlen, "out of memory");
        return NULL;
    }

    size_t got = 0;
    bool ok = true;
    if (content) {
        while (got < content) {
            u32 chunk = (u32)(content - got);
            if (chunk > 0x4000) chunk = 0x4000;
            r = httpcReceiveDataTimeout(&ctx, (u8 *)body + got, chunk, 10000000000ULL);
            if (R_FAILED(r)) { ok = false; break; }
            u32 d = 0;
            if (R_FAILED(httpcGetDownloadSizeState(&ctx, &d, NULL)) || d <= got) break;
            got = d;
        }
    } else {
        /* no Content-Length: use the chunked download call */
        u32 off = 0;
        for (;;) {
            u32 n = 0;
            Result dr = httpcDownloadData(&ctx, (u8 *)body + off, (u32)(cap - off), &n);
            off += n;
            if (dr == (Result)HTTPC_RESULTCODE_DOWNLOADPENDING) {
                if (off >= cap) { ok = false; break; }
                continue;
            }
            if (R_FAILED(dr)) ok = false;
            break;
        }
        got = off;
    }
    body[got] = 0;
    if (!ok || got == 0) {
        httpcCancelConnection(&ctx);
        httpcCloseContext(&ctx);
        free(body);
        set_err(err, errlen, "could not read the answer");
        return NULL;
    }
    httpcCloseContext(&ctx);
    return body;
}

static char *http_get(const char *url, size_t cap, char *err, size_t errlen)
{
    bool tls = false;
    char first[160];
    char *body = http_get_once(url, cap, false, first, sizeof first, &tls);
    if (body) return body;
    if (tls) {
        char second[160];
        body = http_get_once(url, cap, true, second, sizeof second, &tls);
        if (body) return body;
        set_err(err, errlen, "%s; also failed with verification off", second);
        return NULL;
    }
    set_err(err, errlen, "%s", first);
    return NULL;
}

static bool http_download_once(const char *url, const char *path, bool noverify,
                               char *err, size_t errlen, bool *tls_failed)
{
    char cur[1024];
    setstr(cur, sizeof cur, url);
    for (int redirect = 0; redirect < 6; redirect++) {
        httpcContext ctx;
        Result r = httpcOpenContext(&ctx, HTTPC_METHOD_GET, cur, 1);
        if (R_FAILED(r)) {
            set_err(err, errlen, "network open failed (%08lX)", (unsigned long)r);
            return false;
        }
        httpcSetKeepAlive(&ctx, HTTPC_KEEPALIVE_DISABLED);
        httpcAddRequestHeaderField(&ctx, "User-Agent", "ios3ds-launcher/2");
        if (noverify) httpcSetSSLOpt(&ctx, SSLCOPT_DisableVerify);

        r = httpcBeginRequest(&ctx);
        if (R_FAILED(r)) {
            *tls_failed = true;
            httpcCancelConnection(&ctx);
            httpcCloseContext(&ctx);
            set_err(err, errlen, "TLS/HTTP start failed (%08lX)", (unsigned long)r);
            return false;
        }
        u32 status = 0;
        r = httpcGetResponseStatusCodeTimeout(&ctx, &status, 10000000000ULL);
        if (R_FAILED(r)) {
            httpcCancelConnection(&ctx);
            httpcCloseContext(&ctx);
            set_err(err, errlen, "status query failed (%08lX)", (unsigned long)r);
            return false;
        }
        if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
            char loc[1024] = "";
            r = httpcGetResponseHeader(&ctx, "Location", loc, sizeof loc);
            httpcCancelConnection(&ctx);
            httpcCloseContext(&ctx);
            if (R_FAILED(r) || !loc[0]) {
                set_err(err, errlen, "redirect without a Location header");
                return false;
            }
            setstr(cur, sizeof cur, loc);
            continue;
        }
        if (status != 200) {
            httpcCancelConnection(&ctx);
            httpcCloseContext(&ctx);
            set_err(err, errlen, "download returned HTTP %lu", (unsigned long)status);
            return false;
        }

        u32 content = 0;
        httpcGetDownloadSizeState(&ctx, NULL, &content);
        if (content > DL_MAX) {
            httpcCancelConnection(&ctx);
            httpcCloseContext(&ctx);
            set_err(err, errlen, "update is too large (%lu bytes)", (unsigned long)content);
            return false;
        }

        char part[300];
        snprintf(part, sizeof part, "%s.part", path);
        FILE *f = fopen(part, "wb");
        if (!f) {
            httpcCancelConnection(&ctx);
            httpcCloseContext(&ctx);
            set_err(err, errlen, "cannot create %s", part);
            return false;
        }
        u8 buf[0x4000];
        size_t total = 0;
        bool ok = true;
        for (;;) {
            u32 n = 0;
            Result dr = httpcDownloadData(&ctx, buf, sizeof buf, &n);
            if (n) {
                if (fwrite(buf, 1, n, f) != n) { ok = false; break; }
                total += n;
                if (total > DL_MAX) { ok = false; break; }
            }
            if (dr == (Result)HTTPC_RESULTCODE_DOWNLOADPENDING) {
                if (n == 0) { ok = false; break; }
                continue;
            }
            if (R_FAILED(dr)) ok = false;
            break;
        }
        fclose(f);
        if (!ok || total == 0) {
            remove(part);
            httpcCancelConnection(&ctx);
            httpcCloseContext(&ctx);
            set_err(err, errlen, "download was interrupted");
            return false;
        }
        httpcCloseContext(&ctx);
        remove(path);
        if (rename(part, path) != 0) {
            remove(part);
            set_err(err, errlen, "cannot save %s", path);
            return false;
        }
        return true;
    }
    set_err(err, errlen, "too many redirects");
    return false;
}

static bool http_download(const char *url, const char *path,
                          char *err, size_t errlen)
{
    bool tls = false;
    char first[160];
    if (http_download_once(url, path, false, first, sizeof first, &tls)) return true;
    if (tls) {
        char second[160];
        if (http_download_once(url, path, true, second, sizeof second, &tls)) return true;
        set_err(err, errlen, "%s; also failed with verification off", second);
        return false;
    }
    set_err(err, errlen, "%s", first);
    return false;
}

/* ---- the public update flow -------------------------------------------------- */
void update_check(launcher_update_t *u)
{
    u->state = LAUNCHER_UPDATE_CHECKING;
    u->latest[0] = 0;
    u->asset_url[0] = 0;
    u->asset_name[0] = 0;
    u->saved[0] = 0;
    setstr(u->detail, sizeof u->detail, "Contacting GitHub...");

    char err[192] = "";
    char *json = http_get(u->url, BODY_MAX, err, sizeof err);
    if (!json) {
        u->state = LAUNCHER_UPDATE_ERROR;
        setstr(u->detail, sizeof u->detail, err[0] ? err : "network error");
        return;
    }

    char value[160] = "";
    if (u->release_channel) {
        if (!json_string(json, "tag_name", value, sizeof value)) {
            u->state = LAUNCHER_UPDATE_ERROR;
            setstr(u->detail, sizeof u->detail, "GitHub answer has no tag_name");
            free(json);
            return;
        }
        setstr(u->latest, sizeof u->latest, value);
        char title[96] = "";
        json_string(json, "name", title, sizeof title);
        json_zip_url(json, u->asset_url, sizeof u->asset_url);
        if (u->asset_url[0]) base_name(u->asset_url, u->asset_name, sizeof u->asset_name);
        if (same_version(value, u->current)) {
            u->state = LAUNCHER_UPDATE_CURRENT;
            snprintf(u->detail, sizeof u->detail, "You have the newest release (%s).", value);
        } else {
            u->state = LAUNCHER_UPDATE_AVAILABLE;
            snprintf(u->detail, sizeof u->detail, "New release %.60s%.3s%.80s is available.",
                     value, title[0] ? " - " : "", title);
        }
    } else {
        if (!json_string(json, "sha", value, sizeof value)) {
            u->state = LAUNCHER_UPDATE_ERROR;
            setstr(u->detail, sizeof u->detail, "GitHub answer has no commit sha");
            free(json);
            return;
        }
        shorten(value, u->latest, sizeof u->latest);
        char msg[120] = "";
        json_string(json, "message", msg, sizeof msg);
        for (char *p = msg; *p; p++) if (*p == '\n') { *p = 0; break; }
        if (same_commit(value, u->current)) {
            u->state = LAUNCHER_UPDATE_CURRENT;
            snprintf(u->detail, sizeof u->detail, "This build is the newest main commit (%s).", u->latest);
        } else {
            u->state = LAUNCHER_UPDATE_AVAILABLE;
            snprintf(u->detail, sizeof u->detail, "main has a newer commit %.20s%.2s%.100s.",
                     u->latest, msg[0] ? ": " : "", msg);
        }
    }
    free(json);
}

bool update_download(launcher_update_t *u)
{
    if (u->state != LAUNCHER_UPDATE_AVAILABLE || !u->release_channel || !u->asset_url[0]) {
        setstr(u->detail, sizeof u->detail,
               u->release_channel ? "No downloadable release asset found."
                                  : "main builds have no release zip; update from a PC.");
        return false;
    }
    u->state = LAUNCHER_UPDATE_DOWNLOADING;
    setstr(u->detail, sizeof u->detail, "Downloading the release zip...");

    mkdir("sdmc:/ios3ds", 0777);
    mkdir("sdmc:/ios3ds/updates", 0777);
    char path[300];
    const char *name = u->asset_name[0] ? u->asset_name : "ios3ds-update.zip";
    snprintf(path, sizeof path, "sdmc:/ios3ds/updates/%s", name);

    char err[192] = "";
    if (!http_download(u->asset_url, path, err, sizeof err)) {
        u->state = LAUNCHER_UPDATE_ERROR;
        setstr(u->detail, sizeof u->detail, err[0] ? err : "download failed");
        return false;
    }
    u->state = LAUNCHER_UPDATE_DOWNLOADED;
    setstr(u->saved, sizeof u->saved, path);
    snprintf(u->detail, sizeof u->detail,
             "Saved to %.150s. Install it from a PC.", path + 5);
    return true;
}
