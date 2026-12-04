/* DigiPan Next - Copyright (C) 2026 the DigiPan Next authors
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version. It is distributed WITHOUT ANY WARRANTY; see LICENSE. */
#include <stdio.h>
#define _POSIX_C_SOURCE 200809L
#include "pskdx.h"
#include <complex.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
typedef double complex cpx;

#define DX_DEC   32                 /* 8000 -> 250 Hz */
#define DX_BBR   250.0
#define DX_PRE   127
#define DX_SYNC  32
#define DX_DATA  312
#define DX_FRAME (DX_SYNC + DX_DATA)
#define DX_PAY   84
#define DX_INFO  96                 /* 84 payload + 12 CRC */
#define DX_K     9
#define DX_NST   256
#define DX_STEPS (DX_INFO + DX_K - 1)   /* 104 */
#define DX_LC    126                /* correlation length used for acquisition (preamble symbols 1..126) */
#define DX_NT    193                /* front-end FIR taps */
#define DX_ZR    256                /* z ring */
#define DX_BBN   4096
#define DX_QMAX  4096

static const int POLY[3] = { 0557, 0663, 0711 };

/* ---------------- shared tables ---------------- */
static int   g_init = 0;
static signed char g_pre[DX_PRE];       /* +-1 differential values of the preamble */
static signed char g_syn[DX_SYNC];
static uint16_t g_perm[DX_DATA];   /* coded bit i -> position in the frame */
static unsigned char g_white[DX_DATA];
static unsigned char g_out[DX_NST][2];  /* 3 output bits (poly0 = bit2 .. poly2 = bit0) */
static double g_fir[DX_NT];

static double bessel_i0(double x) { double s = 1, t = 1; for (int k = 1; k < 40; k++) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; } return s; }
static int parity(unsigned v) { v ^= v >> 16; v ^= v >> 8; v ^= v >> 4; v ^= v >> 2; v ^= v >> 1; return (int)(v & 1u); }

static void dx_init(void) {
    if (g_init) return;
    /* preamble: m-sequence x^7+x^6+1, length 127 */
    { unsigned r = 0x7F; for (int i = 0; i < DX_PRE; i++) { int b = (int)(r & 1u); unsigned fb = ((r >> 6) ^ (r >> 5)) & 1u; r = ((r << 1) | fb) & 0x7Fu; g_pre[i] = b ? -1 : 1; } }
    /* sync: m-sequence x^5+x^3+1 (31) + one more */
    { unsigned r = 0x1F; for (int i = 0; i < DX_SYNC; i++) { int b = (int)(r & 1u); unsigned fb = ((r >> 4) ^ (r >> 2)) & 1u; r = ((r << 1) | fb) & 0x1Fu; g_syn[i] = (i == 31) ? 1 : (b ? -1 : 1); } }
    /* interleaver: fixed pseudo-random permutation */
    { uint16_t p[DX_DATA]; for (int i = 0; i < DX_DATA; i++) p[i] = (uint16_t)i;
      uint32_t s = 12345u; for (int i = DX_DATA - 1; i > 0; i--) { s = s * 1103515245u + 12345u; int j = (int)((s >> 8) % (unsigned)(i + 1)); uint16_t t = p[i]; p[i] = p[j]; p[j] = t; }
      memcpy(g_perm, p, sizeof p); }
    /* whitening: LFSR x^15+x^14+1 */
    { unsigned r = 0x4A80; for (int i = 0; i < DX_DATA; i++) { g_white[i] = (unsigned char)(r & 1u); unsigned fb = ((r >> 14) ^ (r >> 13)) & 1u; r = ((r << 1) | fb) & 0x7FFFu; } }
    for (int s = 0; s < DX_NST; s++) for (int u = 0; u < 2; u++) {
        unsigned reg = ((unsigned)u << 8) | (unsigned)s;
        g_out[s][u] = (unsigned char)((parity(reg & (unsigned)POLY[0]) << 2) | (parity(reg & (unsigned)POLY[1]) << 1) | parity(reg & (unsigned)POLY[2]));
    }
    /* front-end low-pass: Kaiser windowed sinc, cutoff 48 Hz at 8 kHz */
    { double fc = 48.0 / PSKDX_RATE, beta = 7.0, sum = 0; int m = (DX_NT - 1) / 2;
      for (int i = 0; i < DX_NT; i++) { double x = i - m; double h = (x == 0) ? 2 * fc : sin(2 * M_PI * fc * x) / (M_PI * x);
          double r = x / m; double w = bessel_i0(beta * sqrt(fmax(0.0, 1 - r * r))) / bessel_i0(beta); g_fir[i] = h * w; sum += g_fir[i]; }
      for (int i = 0; i < DX_NT; i++) g_fir[i] /= sum; }
    g_init = 1;
}

static unsigned crc12(const unsigned char *bits, int n) {
    unsigned crc = 0;
    for (int i = 0; i < n; i++) { unsigned fb = ((crc >> 11) & 1u) ^ bits[i]; crc = (crc << 1) & 0xFFFu; if (fb) crc ^= 0x80Fu; }
    return crc;
}
/* 84 payload bits (12 x 7 bit, MSB first) + 12 CRC bits */
static void info_from_text(const unsigned char *ch, unsigned char *info) {
    for (int c = 0; c < PSKDX_CHARS; c++) for (int b = 0; b < 7; b++) info[c * 7 + b] = (unsigned char)((ch[c] >> (6 - b)) & 1u);
    unsigned crc = crc12(info, DX_PAY);
    for (int b = 0; b < 12; b++) info[DX_PAY + b] = (unsigned char)((crc >> (11 - b)) & 1u);
}
/* frame -> 344 differential bits (1 = phase reversal): sync, then the interleaved, whitened coded bits */
static void frame_bits(const unsigned char *info, unsigned char *bits) {
    unsigned char coded[DX_DATA]; int st = 0, n = 0;
    for (int t = 0; t < DX_STEPS; t++) {
        int u = t < DX_INFO ? info[t] : 0;
        unsigned o = g_out[st][u];
        coded[n++] = (unsigned char)((o >> 2) & 1u); coded[n++] = (unsigned char)((o >> 1) & 1u); coded[n++] = (unsigned char)(o & 1u);
        st = (u << (DX_K - 2)) | (st >> 1);
    }
    for (int i = 0; i < DX_SYNC; i++) bits[i] = g_syn[i] < 0;
    for (int i = 0; i < DX_DATA; i++) bits[DX_SYNC + g_perm[i]] = (unsigned char)(coded[i] ^ g_white[g_perm[i]]);
}

/* ================= encoder ================= */
struct pskdx_enc {
    int mode, sps; double fc, amp, nextfc;
    unsigned char q[DX_QMAX]; int qh, qn; unsigned long consumed;
    int active, stage, tail;    /* stage: 0 running, 1 tail symbols, 2 ramp-down symbol, 3 done */
    int pos, sub;               /* symbol index within the transmission, sample within the symbol */
    unsigned char fb[DX_FRAME];
    double sgn, a_prev, a_cur;
    double ph;
};
pskdx_enc *pskdx_enc_new(int mode, double carrier_hz, double amplitude) {
    dx_init();
    pskdx_enc *e = calloc(1, sizeof *e); if (!e) return NULL;
    e->mode = mode; e->sps = mode == PSKDX_DEEP ? 1024 : 512; e->fc = e->nextfc = carrier_hz; e->amp = amplitude;
    return e;
}
void pskdx_enc_free(pskdx_enc *e) { free(e); }
void pskdx_enc_set_freq(pskdx_enc *e, double hz) { e->nextfc = hz; if (!e->active) e->fc = hz; }
int pskdx_enc_put(pskdx_enc *e, const char *t) {
    int n = 0;
    for (; *t; t++) { unsigned char c = (unsigned char)*t; if (c >= 128) continue; if (e->qn >= DX_QMAX) break; e->q[(e->qh + e->qn) % DX_QMAX] = c; e->qn++; n++; }
    return n;
}
void pskdx_enc_clear(pskdx_enc *e) { e->consumed += (unsigned long)e->qn; e->qn = 0; e->qh = 0; }
int pskdx_enc_busy(const pskdx_enc *e) { return e->active || e->qn > 0; }
unsigned long pskdx_enc_consumed(const pskdx_enc *e) { return e->consumed; }
double pskdx_enc_seconds(int mode, int nchars) {
    double rs = mode == PSKDX_DEEP ? 7.8125 : 15.625;
    int frames = (nchars + PSKDX_CHARS - 1) / PSKDX_CHARS; if (frames < 1) frames = 1;
    return (DX_PRE + frames * DX_FRAME + 4) / rs;
}
/* starts the next symbol: sets a_prev / a_cur */
static void enc_start_symbol(pskdx_enc *e) {
    e->a_prev = e->a_cur;
    if (e->stage == 2) { e->a_cur = 0; e->stage = 3; return; }
    if (e->stage == 3) { e->active = 0; return; }
    int b = 0, tailsym = 0;
    if (e->stage == 1) tailsym = 1;
    else {
        int p = e->pos;
        if (p < DX_PRE) { b = g_pre[p] < 0; e->pos++; }
        else {
            int f = (p - DX_PRE) % DX_FRAME;
            if (f == 0 && e->qn == 0) { e->stage = 1; e->tail = 0; tailsym = 1; }
            else {
                if (f == 0) {
                    unsigned char ch[PSKDX_CHARS], info[DX_INFO];
                    for (int i = 0; i < PSKDX_CHARS; i++) {
                        if (e->qn > 0) { ch[i] = e->q[e->qh]; e->qh = (e->qh + 1) % DX_QMAX; e->qn--; e->consumed++; } else ch[i] = 0;
                    }
                    info_from_text(ch, info); frame_bits(info, e->fb);
                }
                b = e->fb[f]; e->pos++;
            }
        }
    }
    if (tailsym) { b = 0; if (++e->tail >= 2) e->stage = 2; }
    if (b) e->sgn = -e->sgn;
    e->a_cur = e->sgn;
}
int pskdx_enc_process(pskdx_enc *e, float *out, int n) {
    for (int i = 0; i < n; i++) {
        if (!e->active) {
            if (e->qn == 0) { out[i] = 0; continue; }
            e->active = 1; e->stage = 0; e->pos = 0; e->tail = 0; e->sgn = 1.0; e->a_prev = e->a_cur = 0.0; e->fc = e->nextfc; e->ph = 0.0;
            e->sub = e->sps;                              /* start a symbol right away */
        }
        if (e->sub >= e->sps) {
            e->sub = 0; enc_start_symbol(e);
            if (!e->active) { out[i] = 0; continue; }
        }
        double u = (double)e->sub / (double)e->sps;
        double a = e->a_prev * (1.0 + cos(M_PI * u)) * 0.5 + e->a_cur * (1.0 - cos(M_PI * u)) * 0.5;
        out[i] = (float)(e->amp * a * cos(e->ph));
        e->ph += 2.0 * M_PI * e->fc / PSKDX_RATE; if (e->ph > 2.0 * M_PI) e->ph -= 2.0 * M_PI;
        e->sub++;
    }
    return e->active;
}

/* ================= decoder ================= */
#define DX_MAXH 21
typedef struct { cpx Yprev; cpx zr[DX_ZR]; float pw[DX_ZR]; int nz; int have; double E; } Hyp;

struct pskdx_dec {
    int mode, S;                  /* S = baseband samples per symbol */
    double rs, fc, search;
    /* front end */
    cpx ph, rot; unsigned long n8; cpx mr[256]; int mi;
    cpx bb[DX_BBN]; unsigned long nb;
    /* acquisition */
    int nh; double fh[DX_MAXH]; cpx *W[DX_MAXH]; double spacing;
    Hyp *hyp;                     /* [nh][S] */
    int pend; unsigned long pend_end; double best_rho; unsigned long best_nb; int best_h, best_tau; cpx best_S;
    double thr, last_rho;
    /* lock */
    int locked; unsigned long next_end; int m;     /* m = symbols since the preamble end, 1-based within the frame cycle */
    double flock; cpx *WL; cpx Yprev; double E; cpx rotz;
    cpx zc[DX_FRAME]; int fpos; int miss;
    int ok, bad; double snr;
    unsigned char wasok;
    char pending[64]; int pn;
};

static void build_table(cpx *W, int S, double f) {
    /* zero-ISI window: c0*p(t-T) + c1*(p(t)+p(t-2T)), p = sin^2 pulse of length 2T, window length 4T */
    const double c0 = 1.41421356, c1 = -0.24264069;
    for (int i = 0; i < 4 * S; i++) {
        double w = 0;
        for (int j = 0; j < 3; j++) {
            int k = i - j * S; if (k < 0 || k >= 2 * S) continue;
            double p = sin(M_PI * (k + 0.5) / (2.0 * S)); p *= p; w += (j == 1 ? c0 : c1) * p;
        }
        W[i] = w * cexp(-I * 2.0 * M_PI * f * i / DX_BBR);
    }
}
static void dec_clear_acq(pskdx_dec *d) {
    for (int h = 0; h < d->nh; h++) for (int t = 0; t < d->S; t++) { Hyp *y = &d->hyp[h * d->S + t]; y->nz = 0; y->have = 0; y->E = 0; }
    d->pend = 0; d->best_rho = 0;
}
static void dec_setup(pskdx_dec *d) {
    for (int h = 0; h < DX_MAXH; h++) { free(d->W[h]); d->W[h] = NULL; }
    free(d->hyp); d->hyp = NULL;
    d->spacing = d->rs / 2.0;
    int k = (int)ceil(d->search / d->spacing); if (k < 0) k = 0;
    d->nh = 2 * k + 1; if (d->nh > DX_MAXH) d->nh = DX_MAXH;
    for (int h = 0; h < d->nh; h++) {
        d->fh[h] = (h - d->nh / 2) * d->spacing;
        d->W[h] = malloc(sizeof(cpx) * (size_t)(4 * d->S)); build_table(d->W[h], d->S, d->fh[h]);
    }
    d->hyp = calloc((size_t)d->nh * (size_t)d->S, sizeof(Hyp));
    dec_clear_acq(d);
}
pskdx_dec *pskdx_dec_new(int mode, double carrier_hz) {
    dx_init();
    pskdx_dec *d = calloc(1, sizeof *d); if (!d) return NULL;
    d->mode = mode; d->rs = mode == PSKDX_DEEP ? 7.8125 : 15.625; d->S = (int)lround(DX_BBR / d->rs);
    d->fc = carrier_hz; d->search = 12.0; d->thr = 4.4;
    d->WL = malloc(sizeof(cpx) * (size_t)(4 * d->S));
    d->ph = 1.0; d->rot = cexp(-I * 2.0 * M_PI * d->fc / PSKDX_RATE);
    dec_setup(d);
    return d;
}
void pskdx_dec_free(pskdx_dec *d) { if (!d) return; for (int h = 0; h < DX_MAXH; h++) free(d->W[h]); free(d->hyp); free(d->WL); free(d); }
void pskdx_dec_reset(pskdx_dec *d) {
    d->locked = 0; d->miss = 0; d->pn = 0; d->nb = 0; d->n8 = 0; d->mi = 0;
    memset(d->mr, 0, sizeof d->mr); memset(d->bb, 0, sizeof d->bb);
    dec_clear_acq(d);
}
void pskdx_dec_set_freq(pskdx_dec *d, double hz) { d->fc = hz; d->rot = cexp(-I * 2.0 * M_PI * d->fc / PSKDX_RATE); pskdx_dec_reset(d); }
void pskdx_dec_set_search(pskdx_dec *d, double hz) { if (hz < 1) hz = 1; if (hz > 30) hz = 30; d->search = hz; dec_setup(d); pskdx_dec_reset(d); }
void pskdx_dec_status(const pskdx_dec *d, pskdx_status *st) {
    st->locked = d->locked; st->freq_hz = d->fc + (d->locked ? d->flock : 0.0); st->snr_db = d->snr; st->rho = d->last_rho;
    st->frames_ok = d->ok; st->frames_bad = d->bad;
}

/* ---- Viterbi (soft, rate 1/3, K=9, terminated) ---- */
static int viterbi(const float *llr, unsigned char *info) {
    static float pm[2][DX_NST]; static unsigned char dec[DX_STEPS][DX_NST];
    float *cur = pm[0], *nxt = pm[1];
    for (int s = 0; s < DX_NST; s++) cur[s] = -1e30f;
    cur[0] = 0;
    for (int t = 0; t < DX_STEPS; t++) {
        float a = llr[3 * t], b = llr[3 * t + 1], c = llr[3 * t + 2], bm[8];
        for (int o = 0; o < 8; o++) bm[o] = ((o & 4) ? -a : a) + ((o & 2) ? -b : b) + ((o & 1) ? -c : c);
        for (int ns = 0; ns < DX_NST; ns++) {
            int u = ns >> 7, s0 = (ns & 0x7F) << 1, s1 = s0 | 1;
            float m0 = cur[s0] + bm[g_out[s0][u]], m1 = cur[s1] + bm[g_out[s1][u]];
            if (m1 > m0) { nxt[ns] = m1; dec[t][ns] = 1; } else { nxt[ns] = m0; dec[t][ns] = 0; }
        }
        float *tmp = cur; cur = nxt; nxt = tmp;
    }
    int st = 0;
    for (int t = DX_STEPS - 1; t >= 0; t--) {
        int u = st >> 7; if (t < DX_INFO) info[t] = (unsigned char)u;
        st = ((st & 0x7F) << 1) | dec[t][st];
    }
    return 0;
}
/* process a finished frame (zc[0..343] hold z = Y_k conj(Y_{k-1})) ; appends text to d->pending */
static void frame_done(pskdx_dec *d) {
    cpx Ss = 0; for (int i = 0; i < DX_SYNC; i++) Ss += d->zc[i] * (double)g_syn[i];
    double E = d->E > 1e-30 ? d->E : 1e-30;
    double rho_sync = cabs(Ss) / (sqrt((double)DX_SYNC) * E);
    float coded[DX_DATA];
    for (int i = 0; i < DX_DATA; i++) {
        int j = g_perm[i];
        double z = creal(d->zc[DX_SYNC + j]) / E;
        coded[i] = (float)(g_white[j] ? -z : z);
    }
    unsigned char info[DX_INFO]; viterbi(coded, info);
    unsigned crc = crc12(info, DX_PAY), got = 0;
    for (int b = 0; b < 12; b++) got = (got << 1) | info[DX_PAY + b];
    int good = (crc == got);
    if (good) {
        for (int c = 0; c < PSKDX_CHARS; c++) { int v = 0; for (int b = 0; b < 7; b++) v = (v << 1) | info[c * 7 + b]; if (v && d->pn < (int)sizeof d->pending - 2) d->pending[d->pn++] = (char)v; }
        d->ok++; d->miss = 0;
        /* decision directed frequency / SNR update from the whole frame */
        unsigned char fb[DX_FRAME]; frame_bits(info, fb);
        cpx S = 0; double n = 0;
        for (int i = 0; i < DX_FRAME; i++) { S += d->zc[i] * (fb[i] ? -1.0 : 1.0); n += 1.0; }
        double diff = carg(S) * d->rs / (2.0 * M_PI);                /* residual offset (z is already derotated by flock) */
        double fnew = d->flock + 0.6 * diff;
        if (fabs(fnew) < d->search + d->rs) { d->flock = fnew; build_table(d->WL, d->S, d->flock); d->rotz = cexp(-I * 2.0 * M_PI * d->flock / d->rs); }
        double A2 = creal(S) / n, sg2 = d->E - A2; if (sg2 < 1e-30) sg2 = 1e-30; if (A2 < 1e-30) A2 = 1e-30;
        d->snr = 10.0 * log10(A2 / sg2 * d->rs / 2500.0); if (d->snr > 30.0) d->snr = 30.0;
    } else if (rho_sync >= 1.8) { d->bad++; const char *m = "[?]"; for (int i = 0; m[i] && d->pn < (int)sizeof d->pending - 2; i++) d->pending[d->pn++] = m[i]; d->miss = 0; }
    else { d->miss++; if (d->miss >= 2) { d->locked = 0; d->miss = 0; dec_clear_acq(d); } }
}
static cpx window_Y(const pskdx_dec *d, unsigned long end, const cpx *W) {
    cpx y = 0; unsigned long t0 = end - (unsigned long)(4 * d->S) + 1;
    for (int i = 0; i < 4 * d->S; i++) y += d->bb[(t0 + (unsigned long)i) & (DX_BBN - 1)] * W[i];
    return y;
}
static void lock_on(pskdx_dec *d) {
    double ph = carg(d->best_S) * d->rs / (2.0 * M_PI);
    double fh = d->fh[d->best_h];
    double diff = ph - fh; diff -= d->rs * floor(diff / d->rs + 0.5);
    d->flock = fh + diff; build_table(d->WL, d->S, d->flock); d->rotz = cexp(-I * 2.0 * M_PI * d->flock / d->rs);
    d->last_rho = d->best_rho;
    d->Yprev = window_Y(d, d->best_nb, d->WL);
    d->next_end = d->best_nb + (unsigned long)d->S; d->fpos = 0; d->miss = 0; d->locked = 1; d->E = cabs(d->Yprev) * cabs(d->Yprev);
    d->snr = -99;
}
static void on_baseband(pskdx_dec *d) {
    unsigned long nb = d->nb;                       /* index of the newest baseband sample */
    if (d->locked) {
        while (d->locked && nb >= d->next_end && d->next_end >= (unsigned long)(4 * d->S)) {
            cpx Y = window_Y(d, d->next_end, d->WL);
            cpx z = Y * conj(d->Yprev) * d->rotz; d->Yprev = Y;
            d->E += (cabs(Y) * cabs(Y) - d->E) / 128.0;
            d->zc[d->fpos++] = z;
            d->next_end += (unsigned long)d->S;
            if (d->fpos == DX_FRAME) { d->fpos = 0; frame_done(d); }
        }
        return;
    }
    if (nb < (unsigned long)(4 * d->S)) return;
    int tau = (int)(nb % (unsigned long)d->S);
    for (int h = 0; h < d->nh; h++) {
        Hyp *y = &d->hyp[h * d->S + tau];
        cpx Y = window_Y(d, nb, d->W[h]);
        double p = cabs(Y) * cabs(Y);
        y->E = y->have ? y->E + (p - y->E) / 64.0 : p;
        if (y->have) { y->zr[y->nz & (DX_ZR - 1)] = Y * conj(y->Yprev); y->pw[y->nz & (DX_ZR - 1)] = (float)p; y->nz++; }
        y->Yprev = Y; y->have = 1;
        if (y->nz >= DX_LC) {
            cpx S = 0; double Ew = 0;
            for (int j = 0; j < DX_LC; j++) { int ix = (y->nz - DX_LC + j) & (DX_ZR - 1); S += y->zr[ix] * (double)(g_pre[1 + j]); Ew += y->pw[ix]; }
            Ew /= DX_LC;
            double rho = cabs(S) / (sqrt((double)DX_LC) * (Ew > 1e-30 ? Ew : 1e-30));
            if (rho > d->thr && !d->pend) { d->pend = 1; d->pend_end = nb + (unsigned long)(8 * d->S); d->best_rho = 0; }
            if (d->pend && rho > d->best_rho) { d->pend_end = nb + (unsigned long)(8 * d->S); d->best_rho = rho; d->best_nb = nb; d->best_h = h; d->best_tau = tau; d->best_S = S; }
        }
    }
    if (d->pend && nb >= d->pend_end) { d->pend = 0; lock_on(d); }
}
int pskdx_dec_process(pskdx_dec *d, const float *in, int n, char *out, int outmax) {
    for (int i = 0; i < n; i++) {
        cpx m = (double)in[i] * d->ph; d->ph *= d->rot;
        if ((d->n8 & 1023u) == 1023u) d->ph /= cabs(d->ph);
        d->mr[d->mi & 255] = m;
        if (((d->n8 + 1) % DX_DEC) == 0) {
            cpx acc = 0;
            for (int k = 0; k < DX_NT; k++) acc += g_fir[k] * d->mr[(d->mi - k) & 255];
            d->nb++; d->bb[d->nb & (DX_BBN - 1)] = acc;
            on_baseband(d);
        }
        d->mi++; d->n8++;
    }
    int w = 0;
    if (d->pn > 0) { for (int i = 0; i < d->pn && w < outmax - 1; i++) out[w++] = d->pending[i]; d->pn = 0; }
    if (w < outmax) out[w] = 0;
    return w;
}
