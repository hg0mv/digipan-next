/* DigiPan Next - Copyright (C) 2026 the DigiPan Next authors
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version. It is distributed WITHOUT ANY WARRANTY; see LICENSE. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "lookup.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "winport.h"
#undef popen
#define popen dp_popen
#undef pclose
#define pclose dp_pclose
#else
#include <unistd.h>
#endif

/* ---- UTF-8 -> ASCII: U+00C0..U+017F by table (generated from Unicode decompositions) ---- */
static const char FOLD[192 + 1] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuytyAaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHh??IiIiIiIiIiIiJjKk?LlLlLlLlLlNnNnNnn??OoOoOoOoRrRrRrSsSsSsSsTtTt??UuUuUuUuUuUuWwYyYZzZzZzs";
void hq_ascii(char *s)
{
    unsigned char *r = (unsigned char *)s, *w = (unsigned char *)s;
    while (*r) {
        if (*r < 0x80) { *w++ = *r++; continue; }
        if ((*r & 0xE0) == 0xC0 && (r[1] & 0xC0) == 0x80) {
            unsigned cp = ((unsigned)(*r & 0x1F) << 6) | (unsigned)(r[1] & 0x3F);
            if (cp >= 0xC0 && cp < 0x180 && FOLD[cp - 0xC0] != '?') *w++ = (unsigned char)FOLD[cp - 0xC0];
            r += 2; continue;
        }
        r++;                                                     /* other multi-byte characters: dropped */
        while ((*r & 0xC0) == 0x80) r++;
    }
    *w = 0;
}

/* ---- a small JSON reader: just enough for the callbook answer ---- */
static const char *ws(const char *p) { while (*p && isspace((unsigned char)*p)) p++; return p; }
static const char *skip_val(const char *p)
{
    p = ws(p);
    if (*p == '"') { for (p++; *p && *p != '"'; p++) if (*p == '\\' && p[1]) p++; return *p ? p + 1 : p; }
    if (*p == '{' || *p == '[') {
        int d = 0;
        while (*p) {
            if (*p == '"') { p = skip_val(p); continue; }
            if (*p == '{' || *p == '[') d++;
            else if (*p == '}' || *p == ']') { if (--d == 0) return p + 1; }
            p++;
        }
        return p;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']') p++;
    return p;
}
/* value of "key" inside the object that starts at obj ('{'); NULL if absent */
static const char *jget(const char *obj, const char *key)
{
    const char *p = obj ? ws(obj) : NULL; size_t kl = strlen(key);
    if (!p || *p != '{') return NULL;
    p++;
    while (*p) {
        p = ws(p);
        if (*p == '}') return NULL;
        if (*p == ',') { p++; continue; }
        if (*p != '"') return NULL;
        const char *ks = p + 1, *ke = skip_val(p) - 1;
        p = ws(skip_val(p));
        if (*p != ':') return NULL;
        p = ws(p + 1);
        if ((size_t)(ke - ks) == kl && !strncmp(ks, key, kl)) return p;
        p = skip_val(p);
    }
    return NULL;
}
static int hexv(int c) { return isdigit(c) ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1; }
/* string value -> out (UTF-8). Returns 1 for a string, 0 for null/missing/other */
static int jstr(const char *v, char *out, size_t n)
{
    size_t o = 0;
    if (n) out[0] = 0;
    if (!v || *v != '"' || !n) return 0;
    for (v++; *v && *v != '"'; v++) {
        unsigned cp; int raw = 1;                               /* raw: a byte of the answer's own UTF-8, copied as is */
        if (*v == '\\') {
            raw = 0; v++;
            switch (*v) {
            case 'n': case 't': case 'r': cp = ' '; break;
            case 'u': {
                int a = hexv(v[1]), b = a < 0 ? -1 : hexv(v[2]), c2 = b < 0 ? -1 : hexv(v[3]), d = c2 < 0 ? -1 : hexv(v[4]);
                if (d < 0) { cp = '?'; break; }
                cp = (unsigned)(a << 12 | b << 8 | c2 << 4 | d); v += 4; break; }
            case 0: cp = 0; v--; break;
            default: cp = (unsigned char)*v; break;
            }
            if (!cp) continue;
        } else cp = (unsigned char)*v;
        if (raw || cp < 0x80) { if (o + 1 < n) out[o++] = (char)cp; }
        else if (cp < 0x800) { if (o + 2 < n) { out[o++] = (char)(0xC0 | (cp >> 6)); out[o++] = (char)(0x80 | (cp & 0x3F)); } }
        else { if (o + 3 < n) { out[o++] = (char)(0xE0 | (cp >> 12)); out[o++] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[o++] = (char)(0x80 | (cp & 0x3F)); } }
    }
    out[o] = 0;
    return 1;
}

/* ---- curl through a private config file ---- */
static void cfg_quote(char *dst, size_t n, const char *s)       /* curl config string escapes */
{
    size_t o = 0;
    for (; *s && o + 3 < n; s++) {
        if (*s == '\\' || *s == '"') dst[o++] = '\\';
        if ((unsigned char)*s >= 32) dst[o++] = *s;
    }
    dst[o] = 0;
}
static void json_quote(char *dst, size_t n, const char *s)
{
    size_t o = 0;
    for (; *s && o + 3 < n; s++) {
        if (*s == '\\' || *s == '"') dst[o++] = '\\';
        if ((unsigned char)*s >= 32) dst[o++] = *s;
    }
    dst[o] = 0;
}
static int run_curl(const char *cfg, char *resp, size_t rn, char *err, size_t en)
{
    char path[512]; FILE *f = NULL;
#ifdef _WIN32
    char td[400]; DWORD tl = GetTempPathA(sizeof td, td); if (!tl || tl >= sizeof td) strcpy(td, ".\\");
    snprintf(path, sizeof path, "%sdp_%lu_%lu.cfg", td, (unsigned long)GetCurrentProcessId(), (unsigned long)GetTickCount());
    f = fopen(path, "wb");
#else
    const char *td = getenv("TMPDIR"); if (!td || !*td) td = "/tmp";
    snprintf(path, sizeof path, "%s/dp_XXXXXX", td);
    int fd = mkstemp(path); if (fd >= 0) f = fdopen(fd, "w");
#endif
    if (!f) { snprintf(err, en, "cannot create a temporary file"); return -1; }
    fputs(cfg, f); fclose(f);
    char cmd[700];
#ifdef _WIN32
    snprintf(cmd, sizeof cmd, "curl.exe -sS --max-time 15 -A \"DigiPanNext/0.5\" -K \"%s\"", path);
#else
    snprintf(cmd, sizeof cmd, "curl -sS --max-time 15 -A 'DigiPanNext/0.5' -K '%s' 2>&1", path);
#endif
    FILE *p = popen(cmd, "r");
    if (!p) { remove(path);
#ifdef _WIN32
        snprintf(err, en, "cannot run curl.exe (needs Windows 10+)");
#else
        snprintf(err, en, "cannot run curl (sudo apt install curl)");
#endif
        return -1; }
    size_t len = 0, k;
    while (len + 1 < rn && (k = fread(resp + len, 1, rn - 1 - len, p)) > 0) len += k;
    resp[len] = 0;
    int rc = pclose(p); remove(path);
    if (rc != 0 && len == 0) { snprintf(err, en, "no network? (curl failed)"); return -1; }
    const char *b = ws(resp);
    if (*b != '{') {                                            /* curl's own error text (Linux: stderr merged) */
        char *nl = strchr(resp, '\n'); if (nl) *nl = 0;
        snprintf(err, en, "%.80s", *resp ? resp : "no answer");
        return -1;
    }
    return 0;
}

static char tok[700], tok_for[200]; static time_t tok_exp;
static const char *base_url(void) { const char *b = getenv("DIGIPAN_HQ_BASE"); return (b && *b) ? b : "https://www.hamqth.com"; }
static int http_status(const char *json)
{
    const char *s = jget(json, "status");
    return (s && isdigit((unsigned char)*s)) ? atoi(s) : 0;
}
static int hq_login(const char *user, const char *secret, char *err, size_t en)
{
    char cred[200]; snprintf(cred, sizeof cred, "%s\n%s", user, secret);
    if (tok[0] && !strcmp(cred, tok_for) && time(NULL) < tok_exp - 60) return 0;
    tok[0] = 0;
    if (!strncmp(secret, "hqk_", 4)) {                       /* an API key is used as the token itself */
        snprintf(tok, sizeof tok, "%s", secret); snprintf(tok_for, sizeof tok_for, "%s", cred); tok_exp = time(NULL) + 86400 * 365; return 0;
    }
    char ju[100], jp[200], body[400], q[900], cfg[1400], resp[4096];
    json_quote(ju, sizeof ju, user); json_quote(jp, sizeof jp, secret);
    snprintf(body, sizeof body, "{\"callsign\":\"%s\",\"password\":\"%s\"}", ju, jp);
    cfg_quote(q, sizeof q, body);
    snprintf(cfg, sizeof cfg, "url = \"%s/api/v2/login\"\nheader = \"Content-Type: application/json\"\ndata = \"%s\"\n", base_url(), q);
    if (run_curl(cfg, resp, sizeof resp, err, en) != 0) return -1;
    char t[700];
    if (jstr(jget(resp, "token"), t, sizeof t) && t[0]) {
        const char *ex = jget(resp, "expiresIn"); long secs = (ex && isdigit((unsigned char)*ex)) ? atol(ex) : 3600;
        snprintf(tok, sizeof tok, "%s", t); snprintf(tok_for, sizeof tok_for, "%s", cred); tok_exp = time(NULL) + secs;
        return 0;
    }
    int st = http_status(resp);
    if (st == 401) snprintf(err, en, "HamQTH: wrong user name or password");
    else if (st == 429) snprintf(err, en, "HamQTH: too many wrong passwords, wait a while");
    else snprintf(err, en, "HamQTH login failed%s", st ? "" : " (unexpected answer)");
    return -1;
}

int hq_lookup(const char *user, const char *secret, const char *call, hq_info *out, char *err, size_t en)
{
    memset(out, 0, sizeof *out);
    if (!secret || !*secret) { snprintf(err, en, "no HamQTH password set"); return -1; }
    if (!user || !*user) { snprintf(err, en, "no HamQTH user set"); return -1; }
    char c[40]; size_t j = 0;
    for (const char *p = call; *p && j + 4 < sizeof c; p++) {
        if (isalnum((unsigned char)*p)) c[j++] = (char)toupper((unsigned char)*p);
        else if (*p == '/') { c[j++] = '%'; c[j++] = '2'; c[j++] = 'F'; }
    }
    c[j] = 0;
    if (!j) { snprintf(err, en, "no callsign"); return -1; }
    for (int attempt = 0; attempt < 2; attempt++) {
        if (hq_login(user, secret, err, en) != 0) return -1;
        char tq[720], cfg[1500], resp[16384];
        cfg_quote(tq, sizeof tq, tok);
        snprintf(cfg, sizeof cfg, "url = \"%s/api/v2/callbook/%s?app=DigiPanNext\"\nheader = \"Authorization: Bearer %s\"\nheader = \"Accept: application/json\"\n", base_url(), c, tq);
        if (run_curl(cfg, resp, sizeof resp, err, en) != 0) return -1;
        if (jget(resp, "callsign")) {
            const char *nick = jget(resp, "nick"), *nm = jget(resp, "name"), *loc = jget(resp, "location");
            char nk[48] = "", fn[80] = "";
            jstr(nick, nk, sizeof nk); jstr(nm, fn, sizeof fn);
            if (nk[0]) snprintf(out->name, sizeof out->name, "%.47s", nk);
            else { char *sp = strchr(fn, ' '); if (sp) *sp = 0; snprintf(out->name, sizeof out->name, "%.47s", fn); }
            jstr(jget(resp, "qth"), out->qth, sizeof out->qth);
            jstr(jget(resp, "country"), out->country, sizeof out->country);
            jstr(jget(loc, "grid"), out->grid, sizeof out->grid);
            hq_ascii(out->name); hq_ascii(out->qth); hq_ascii(out->country);
            return 1;
        }
        int st = http_status(resp);
        if (st == 404) return 0;
        if (st == 401 && attempt == 0) { tok[0] = 0; continue; }          /* token expired: log in again once */
        if (st == 401) snprintf(err, en, "HamQTH: not authorised (wrong password or key?)");
        else if (st == 429) snprintf(err, en, "HamQTH: too many requests, wait a while");
        else snprintf(err, en, "HamQTH error %d", st);
        return -1;
    }
    return -1;
}
