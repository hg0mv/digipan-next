/* DigiPan Next - Copyright (C) 2026 the DigiPan Next authors
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version. It is distributed WITHOUT ANY WARRANTY; see LICENSE. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "pskrep.h"
#include <ctype.h>
#include <limits.h>
#include <math.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <process.h>
#include "winport.h"
#undef popen
#define popen dp_popen
#undef pclose
#define pclose dp_pclose
#define getpid _getpid
#define nanosleep(a,b) __extension__({ Sleep((DWORD)((a)->tv_sec*1000+(a)->tv_nsec/1000000)); 0; })
#else
#include <netdb.h>
#endif
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif
#include <time.h>

#define QMAX 400
#define SEEN_MAX 512
#define MIN_REPORT_GAP 600        /* same station is reported at most every 10 minutes */
#define SEND_INTERVAL 300         /* at most one datagram per 5 minutes (PSK Reporter rule), plus a little jitter */
#define TID_RX 0x50E2
#define TID_TX 0x50E3
#define ENT 30351u

struct pskrep {
    pthread_t th; pthread_mutex_t mu; int running, enabled, test;
    char call[24], loc[10], ant[64], sw[48];
    pskrep_spot q[QMAX]; int nq;
    struct { char call[24]; time_t t; } seen[SEEN_MAX]; int nseen;
    uint32_t domain, seq; int sock; int sent_total; time_t last_send, next_send; char status[96];
};

static void put16(uint8_t *b, size_t *o, unsigned v) { b[(*o)++] = (uint8_t)(v >> 8); b[(*o)++] = (uint8_t)v; }
static void put32(uint8_t *b, size_t *o, uint32_t v) { for (int i = 3; i >= 0; i--) b[(*o)++] = (uint8_t)(v >> (8 * i)); }
static int putstr(uint8_t *b, size_t *o, size_t cap, const char *s) {
    size_t n = strlen(s); if (n > 254) n = 254;
    if (*o + 1 + n > cap) return -1;
    b[(*o)++] = (uint8_t)n; memcpy(b + *o, s, n); *o += n; return 0;
}
static void pad4(uint8_t *b, size_t *o, size_t start) { while (((*o) - start) & 3u) b[(*o)++] = 0; }
static void put_field(uint8_t *b, size_t *o, unsigned id, unsigned len, int enterprise) {
    put16(b, o, enterprise ? (0x8000u | id) : id); put16(b, o, len); if (enterprise) put32(b, o, ENT);
}

size_t pskrep_build(const char *rxcall, const char *loc, const char *ant, const char *software, uint32_t domain, uint32_t seq,
                    const pskrep_spot *s, int n, int test, time_t now, uint8_t *buf, size_t cap, int *used) {
    size_t o = 0, st; *used = 0;
    if (cap < 600) return 0;
    put16(buf, &o, 10); put16(buf, &o, 0); put32(buf, &o, (uint32_t)now); put32(buf, &o, seq); put32(buf, &o, domain);
    /* receiver descriptor: options template set (id 3), template 0x50E2, 4 fields, 1 scope field */
    st = o; put16(buf, &o, 3); put16(buf, &o, 0); put16(buf, &o, TID_RX); put16(buf, &o, 4); put16(buf, &o, 1);
    put_field(buf, &o, 2, 0xFFFF, 1); put_field(buf, &o, 4, 0xFFFF, 1); put_field(buf, &o, 8, 0xFFFF, 1); put_field(buf, &o, 9, 0xFFFF, 1);
    pad4(buf, &o, st); buf[st + 2] = (uint8_t)((o - st) >> 8); buf[st + 3] = (uint8_t)(o - st);
    /* sender descriptor: template set (id 2), template 0x50E3: senderCallsign, frequency(5), sNR(1), mode, informationSource(1), flowStartSeconds(4) */
    st = o; put16(buf, &o, 2); put16(buf, &o, 0); put16(buf, &o, TID_TX); put16(buf, &o, 6);
    put_field(buf, &o, 1, 0xFFFF, 1); put_field(buf, &o, 5, 5, 1); put_field(buf, &o, 6, 1, 1); put_field(buf, &o, 10, 0xFFFF, 1); put_field(buf, &o, 11, 1, 1);
    put_field(buf, &o, 150, 4, 0);
    pad4(buf, &o, st); buf[st + 2] = (uint8_t)((o - st) >> 8); buf[st + 3] = (uint8_t)(o - st);
    /* receiver record */
    st = o; put16(buf, &o, TID_RX); put16(buf, &o, 0);
    if (putstr(buf, &o, cap, rxcall) || putstr(buf, &o, cap, loc) || putstr(buf, &o, cap, software) || putstr(buf, &o, cap, ant)) return 0;
    pad4(buf, &o, st); buf[st + 2] = (uint8_t)((o - st) >> 8); buf[st + 3] = (uint8_t)(o - st);
    /* sender records */
    if (n > 0) {
        st = o; put16(buf, &o, TID_TX); put16(buf, &o, 0);
        int k = 0;
        for (; k < n; k++) {
            size_t need = 1 + strlen(s[k].call) + 5 + 1 + 1 + strlen(s[k].mode) + 1 + 4 + 8;
            if (o + need + 4 > cap || o + need > 1400 - 4) break;       /* keep a datagram below ~1400 bytes */
            putstr(buf, &o, cap, s[k].call);
            uint64_t f = (uint64_t)(s[k].freq_hz + 0.5);
            for (int i = 4; i >= 0; i--) buf[o++] = (uint8_t)(f >> (8 * i));
            buf[o++] = (uint8_t)(int8_t)(s[k].snr < -127 ? -127 : s[k].snr > 127 ? 127 : s[k].snr);
            putstr(buf, &o, cap, s[k].mode);
            buf[o++] = (uint8_t)(test ? 0x81 : 0x01);
            put32(buf, &o, (uint32_t)s[k].t);
        }
        pad4(buf, &o, st); buf[st + 2] = (uint8_t)((o - st) >> 8); buf[st + 3] = (uint8_t)(o - st);
        *used = k;
    }
    buf[2] = (uint8_t)(o >> 8); buf[3] = (uint8_t)o;
    return o;
}

static void *worker(void *arg) {
    pskrep *r = arg;
    while (1) {
        struct timespec ts = {1, 0}; nanosleep(&ts, NULL);
        pthread_mutex_lock(&r->mu);
        if (!r->running) { pthread_mutex_unlock(&r->mu); break; }
        time_t now = time(NULL);
        if (r->enabled && r->nq > 0 && r->call[0] && now >= r->next_send) {
            pskrep_spot batch[100]; int nb = r->nq < 100 ? r->nq : 100;
            memcpy(batch, r->q, sizeof(pskrep_spot) * (size_t)nb);
            char rc[24], lc[10], an[64], sw[48]; int test = r->test; uint32_t dom = r->domain, seq = r->seq;
            snprintf(rc, sizeof rc, "%s", r->call); snprintf(lc, sizeof lc, "%s", r->loc); snprintf(an, sizeof an, "%s", r->ant); snprintf(sw, sizeof sw, "%s", r->sw);
            pthread_mutex_unlock(&r->mu);
            uint8_t pkt[2000]; int used = 0;
            size_t len = pskrep_build(rc, lc, an, sw, dom, seq, batch, nb, test, now, pkt, sizeof pkt, &used);
            const char *host = "report.pskreporter.info"; int port = 4739;   /* test mode = same server, records carry the test bit (informationSource 0x81) */
            if (getenv("DIGIPAN_PSKR_HOST")) host = getenv("DIGIPAN_PSKR_HOST");
            if (getenv("DIGIPAN_PSKR_PORT")) port = atoi(getenv("DIGIPAN_PSKR_PORT"));
            char ps[16]; snprintf(ps, sizeof ps, "%d", port);
            struct addrinfo hints, *ai = NULL; memset(&hints, 0, sizeof hints); hints.ai_family = AF_INET; hints.ai_socktype = SOCK_DGRAM;
            int ok = 0; char st[96] = "";
            if (len == 0) snprintf(st, sizeof st, "internal error: packet build failed");
            else if (getaddrinfo(host, ps, &hints, &ai) != 0 || !ai) snprintf(st, sizeof st, "cannot resolve %.40s", host);
            else {
                if (r->sock < 0) r->sock = (int)socket(AF_INET, SOCK_DGRAM, 0);          /* one socket: the same source port for all datagrams */
                #ifdef _WIN32
                if (r->sock >= 0 && sendto((SOCKET)r->sock, (const char *)pkt, (int)len, 0, ai->ai_addr, (int)ai->ai_addrlen) == (int)len) ok = 1;
#else
                if (r->sock >= 0 && sendto(r->sock, pkt, len, 0, ai->ai_addr, ai->ai_addrlen) == (ssize_t)len) ok = 1;
#endif
                else snprintf(st, sizeof st, "send failed");
                freeaddrinfo(ai);
            }
            pthread_mutex_lock(&r->mu);
            if (ok) {
                r->seq += (uint32_t)used; r->sent_total += used; r->last_send = now;
                memmove(r->q, r->q + used, sizeof(pskrep_spot) * (size_t)(r->nq - used)); r->nq -= used;
                snprintf(r->status, sizeof r->status, "sent %d report(s) to %.40s:%d", used, host, port);
                r->next_send = now + SEND_INTERVAL + (time_t)(rand() % 30);
            } else { snprintf(r->status, sizeof r->status, "%s", st); r->next_send = now + 60; }
        }
        pthread_mutex_unlock(&r->mu);
    }
    return NULL;
}

pskrep *pskrep_new(const char *software) {
    pskrep *r = calloc(1, sizeof *r); if (!r) return NULL;
#ifdef _WIN32
    wp_net_init();
#endif
    pthread_mutex_init(&r->mu, NULL); r->sock = -1; r->running = 1;
    snprintf(r->sw, sizeof r->sw, "%s", software ? software : "DigiPan Next");
    srand((unsigned)time(NULL) ^ (unsigned)getpid()); r->domain = ((uint32_t)rand() << 16) ^ (uint32_t)rand() ^ (uint32_t)getpid();
    r->next_send = time(NULL) + (getenv("DIGIPAN_PSKR_FAST") ? 2 : 90); snprintf(r->status, sizeof r->status, "off");
    if (pthread_create(&r->th, NULL, worker, r) != 0) { free(r); return NULL; }
    return r;
}
void pskrep_free(pskrep *r) {
    if (!r) return;
    pthread_mutex_lock(&r->mu); r->running = 0; pthread_mutex_unlock(&r->mu);
    pthread_join(r->th, NULL);
#ifdef _WIN32
    if (r->sock >= 0) closesocket((SOCKET)r->sock);
#else
    if (r->sock >= 0) close(r->sock);
#endif
    free(r);
}
int pskrep_loc_valid(const char *s) {
    size_t n = s ? strlen(s) : 0; if (n != 4 && n != 6) return 0;
    if (!isalpha((unsigned char)s[0]) || !isalpha((unsigned char)s[1]) || toupper((unsigned char)s[0]) > 'R' || toupper((unsigned char)s[1]) > 'R') return 0;
    if (!isdigit((unsigned char)s[2]) || !isdigit((unsigned char)s[3])) return 0;
    if (n == 6) { for (int i = 4; i < 6; i++) if (!isalpha((unsigned char)s[i]) || toupper((unsigned char)s[i]) > 'X') return 0; }
    return 1;
}
void pskrep_set_station(pskrep *r, const char *call, const char *locator, const char *antenna) {
    pthread_mutex_lock(&r->mu);
    snprintf(r->call, sizeof r->call, "%.20s", call ? call : ""); for (char *p = r->call; *p; p++) *p = (char)toupper((unsigned char)*p);
    snprintf(r->loc, sizeof r->loc, "%.6s", locator ? locator : "");
    for (size_t i = 0; r->loc[i]; i++) r->loc[i] = (char)(i < 2 ? toupper((unsigned char)r->loc[i]) : tolower((unsigned char)r->loc[i]));
    snprintf(r->ant, sizeof r->ant, "%.60s", antenna ? antenna : "");
    pthread_mutex_unlock(&r->mu);
}
void pskrep_set_enabled(pskrep *r, int on) {
    pthread_mutex_lock(&r->mu); r->enabled = on ? 1 : 0; if (!on) { r->nq = 0; snprintf(r->status, sizeof r->status, "off"); } else if (!strcmp(r->status, "off")) snprintf(r->status, sizeof r->status, "on, waiting for stations"); pthread_mutex_unlock(&r->mu);
}
void pskrep_set_test(pskrep *r, int on) { pthread_mutex_lock(&r->mu); r->test = on ? 1 : 0; pthread_mutex_unlock(&r->mu); }
static int plausible_call(const char *c) {
    size_t n = strlen(c); if (n < 3 || n > 20) return 0;
    int dig = 0, al = 0; for (size_t i = 0; i < n; i++) { if (isdigit((unsigned char)c[i])) dig = 1; else if (isalpha((unsigned char)c[i])) al = 1; else if (c[i] != '/') return 0; }
    return dig && al;
}
int pskrep_spot_add(pskrep *r, const char *call, double freq_hz, int snr_db, const char *mode) {
    if (!r || !call || !plausible_call(call) || freq_hz < 100e3 || freq_hz > 1e12) return 0;
    char c[24]; snprintf(c, sizeof c, "%.20s", call); for (char *p = c; *p; p++) *p = (char)toupper((unsigned char)*p);
    time_t now = time(NULL); int ret = 0;
    pthread_mutex_lock(&r->mu);
    if (r->enabled && r->call[0] && pskrep_loc_valid(r->loc) && strcmp(c, r->call) != 0 && r->nq < QMAX) {
        int k = -1; for (int i = 0; i < r->nseen; i++) if (!strcmp(r->seen[i].call, c)) { k = i; break; }
        if (k < 0) { if (r->nseen < SEEN_MAX) k = r->nseen++; else { k = 0; for (int i = 1; i < SEEN_MAX; i++) if (r->seen[i].t < r->seen[k].t) k = i; } snprintf(r->seen[k].call, sizeof r->seen[k].call, "%s", c); r->seen[k].t = 0; }
        if (now - r->seen[k].t >= MIN_REPORT_GAP) {
            r->seen[k].t = now;
            pskrep_spot *s = &r->q[r->nq++]; memset(s, 0, sizeof *s);
            snprintf(s->call, sizeof s->call, "%s", c); s->freq_hz = freq_hz; s->snr = snr_db; snprintf(s->mode, sizeof s->mode, "%.10s", mode ? mode : "PSK31"); s->t = now; ret = 1;
        }
    }
    pthread_mutex_unlock(&r->mu);
    return ret;
}
void pskrep_stats(pskrep *r, int *queued, int *sent_total, time_t *last_send, char *status, size_t n) {
    pthread_mutex_lock(&r->mu);
    if (queued) *queued = r->nq;
    if (sent_total) *sent_total = r->sent_total;
    if (last_send) *last_send = r->last_send;
    if (status && n) snprintf(status, n, "%s", r->status);
    pthread_mutex_unlock(&r->mu);
}

/* ---- query ---- */
static int xml_attr(const char *tag, const char *name, char *out, size_t n) {
    char key[40]; snprintf(key, sizeof key, " %s=\"", name);
    const char *p = strstr(tag, key); if (!p) return 0;
    p += strlen(key); size_t i = 0; while (*p && *p != '"' && i + 1 < n) out[i++] = *p++; out[i] = 0; return 1;
}
int pskrep_heard(const char *call, int minutes, const char *contact, pskrep_hit *out, int max, char *err, size_t errn) {
    char c[32]; size_t j = 0;
    for (const char *p = call; *p && j + 4 < sizeof c; p++) { if (isalnum((unsigned char)*p)) c[j++] = (char)toupper((unsigned char)*p); else if (*p == '/') { c[j++] = '%'; c[j++] = '2'; c[j++] = 'F'; } }
    c[j] = 0; if (!j) { snprintf(err, errn, "no callsign set"); return -1; }
    if (minutes < 5) minutes = 5;
    if (minutes > 1440) minutes = 1440;
    char cmd[700], ct[120] = "";
    if (contact && *contact) { char e[80]; size_t k = 0; for (const char *p = contact; *p && k + 4 < sizeof e; p++) { if (isalnum((unsigned char)*p) || strchr("@.-_", *p)) e[k++] = *p; } e[k] = 0; snprintf(ct, sizeof ct, "&appcontact=%s", e); }
    const char *over = getenv("DIGIPAN_PSKR_CMD");
    if (over) snprintf(cmd, sizeof cmd, "%s", over);
#ifdef _WIN32
    else snprintf(cmd, sizeof cmd, "curl.exe -sS --compressed --max-time 25 -A \"DigiPanNext/0.6\" \"https://retrieve.pskreporter.info/query?senderCallsign=%s&flowStartSeconds=-%d&rronly=1&rptlimit=300%s\"", c, minutes * 60, ct);
    FILE *f = popen(cmd, "r"); if (!f) { snprintf(err, errn, "cannot run curl.exe (needs Windows 10+)"); return -1; }
#else
    else snprintf(cmd, sizeof cmd, "curl -sS --compressed --max-time 25 -A 'DigiPanNext/0.6' 'https://retrieve.pskreporter.info/query?senderCallsign=%s&flowStartSeconds=-%d&rronly=1&rptlimit=300%s' 2>&1", c, minutes * 60, ct);
    FILE *f = popen(cmd, "r"); if (!f) { snprintf(err, errn, "cannot run curl (sudo apt install curl)"); return -1; }
#endif
    size_t cap = 1 << 20, len = 0; char *buf = malloc(cap); if (!buf) { pclose(f); return -1; }
    size_t k; while ((k = fread(buf + len, 1, cap - 1 - len, f)) > 0) { len += k; if (len >= cap - 1) break; }
    buf[len] = 0; int rc = pclose(f);
    if (!strstr(buf, "<receptionReport") && !strstr(buf, "<receptionReports")) {
        if (rc != 0 || len == 0) snprintf(err, errn, "query failed (%s)", rc == 127 << 8 ? "curl not installed" : "no network?");
        else snprintf(err, errn, "unexpected answer from PSK Reporter");
        free(buf); return -1;
    }
    int n = 0; const char *p = buf;
    while (n < max && (p = strstr(p, "<receptionReport ")) != NULL) {
        const char *e = strchr(p, '>'); if (!e) break;
        char tag[800]; size_t tl = (size_t)(e - p); if (tl >= sizeof tag) tl = sizeof tag - 1; memcpy(tag, p, tl); tag[tl] = 0; p = e;
        pskrep_hit *h = &out[n]; memset(h, 0, sizeof *h); char v[40];
        if (!xml_attr(tag, "receiverCallsign", h->receiver, sizeof h->receiver)) continue;
        if (xml_attr(tag, "receiverLocator", h->locator, sizeof h->locator)) {}
        if (xml_attr(tag, "frequency", v, sizeof v)) h->freq_hz = atof(v);
        if (xml_attr(tag, "flowStartSeconds", v, sizeof v)) h->t = (time_t)atol(v);
        if (xml_attr(tag, "sNR", v, sizeof v)) { h->snr = atoi(v); h->has_snr = 1; }
        xml_attr(tag, "mode", h->mode, sizeof h->mode);
        n++;
    }
    free(buf);
    for (int a = 1; a < n; a++) { pskrep_hit t = out[a]; int b = a - 1; while (b >= 0 && out[b].t < t.t) { out[b + 1] = out[b]; b--; } out[b + 1] = t; }   /* newest first */
    return n;
}
int pskrep_loc_ll(const char *l, double *lat, double *lon) {
    if (!pskrep_loc_valid(l)) return 0;
    double lo = (toupper((unsigned char)l[0]) - 'A') * 20.0 - 180.0 + (l[2] - '0') * 2.0, la = (toupper((unsigned char)l[1]) - 'A') * 10.0 - 90.0 + (l[3] - '0') * 1.0;
    if (strlen(l) == 6) { lo += (toupper((unsigned char)l[4]) - 'A') * (2.0 / 24) + 1.0 / 24; la += (toupper((unsigned char)l[5]) - 'A') * (1.0 / 24) + 0.5 / 24; }
    else { lo += 1.0; la += 0.5; }
    *lat = la; *lon = lo; return 1;
}
double pskrep_dist_km(double la1, double lo1, double la2, double lo2) {
    double r = 3.14159265358979323846 / 180.0, dl = (lo2 - lo1) * r, a = sin((la2 - la1) * r / 2), b = sin(dl / 2);
    double h = a * a + cos(la1 * r) * cos(la2 * r) * b * b; return 2 * 6371.0 * asin(sqrt(h));
}
