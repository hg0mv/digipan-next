/* DigiPan Next - Copyright (C) 2026 the DigiPan Next authors
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version. It is distributed WITHOUT ANY WARRANTY; see LICENSE. */
/*
 * psk31.c - BPSK31 enkoder + streaming dekoder (lasd psk31.h).
 * Fordítás: gcc -O2 -c psk31.c     (csak a szabvanyos C es a libm kell: -lm)
 */
#include "psk31.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* --- varicode-tabla (a mukodo kotegelt dekoderbol atvéve) --- */
typedef struct { int len; unsigned val; char ch; } VEnt;
static VEnt VT[128];
static int  NV = 0;

static void addv(const char *b, char c)
{
    int len = (int)strlen(b);
    unsigned v = 0;
    for (int i = 0; i < len; i++) v = (v << 1) | (unsigned)(b[i] - '0');
    VT[NV].len = len; VT[NV].val = v; VT[NV].ch = c; NV++;
}

static void build_varicode(void)
{
    addv("1",' ');          addv("111111111",'!');  addv("101011111",'"');
    addv("111110101",'#');  addv("111011011",'$');  addv("1011010101",'%');
    addv("1010111011",'&'); addv("101111111",'\''); addv("11111011",'(');
    addv("11110111",')');   addv("101101111",'*');  addv("111011111",'+');
    addv("1110101",',');    addv("110101",'-');     addv("1010111",'.');
    addv("110101111",'/');  addv("10110111",'0');   addv("10111101",'1');
    addv("11101101",'2');   addv("11111111",'3');   addv("101110111",'4');
    addv("101011011",'5');  addv("101101011",'6');  addv("110101101",'7');
    addv("110101011",'8');  addv("110110111",'9');  addv("11110101",':');
    addv("110111101",';');  addv("111101101",'<');  addv("1010101",'=');
    addv("111010111",'>');  addv("1010101111",'?'); addv("1010111101",'@');
    addv("1111101",'A');    addv("11101011",'B');   addv("10101101",'C');
    addv("10110101",'D');   addv("1110111",'E');    addv("11011011",'F');
    addv("11111101",'G');   addv("101010101",'H');  addv("1111111",'I');
    addv("111111101",'J');  addv("101111101",'K');  addv("11010111",'L');
    addv("10111011",'M');   addv("11011101",'N');   addv("10101011",'O');
    addv("11010101",'P');   addv("111011101",'Q');  addv("10101111",'R');
    addv("1101111",'S');    addv("1101101",'T');    addv("101010111",'U');
    addv("110110101",'V');  addv("101011101",'W');  addv("101110101",'X');
    addv("101111011",'Y');  addv("1010101101",'Z'); addv("111110111",'[');
    addv("111101111",'\\'); addv("111111011",']');  addv("1010111111",'^');
    addv("101101101",'_');  addv("1011011111",'`'); addv("1011",'a');
    addv("1011111",'b');    addv("101111",'c');     addv("101101",'d');
    addv("11",'e');         addv("111101",'f');     addv("1011011",'g');
    addv("101011",'h');     addv("1101",'i');       addv("111101011",'j');
    addv("10111111",'k');   addv("11011",'l');      addv("111011",'m');
    addv("1111",'n');       addv("111",'o');        addv("111111",'p');
    addv("110111111",'q');  addv("10101",'r');      addv("10111",'s');
    addv("101",'t');        addv("110111",'u');     addv("1111011",'v');
    addv("1101011",'w');    addv("11011111",'x');   addv("1011101",'y');
    addv("111010101",'z');  addv("1010110111",'{'); addv("110111011",'|');
    addv("1010110101",'}'); addv("1011010111",'~'); addv("11101",'\n');
    addv("11111",'\r');     addv("11101111",'\t');
}


/* ===================================================================== */
#define NH      32          /* idozitesi hipotezisek szama (1 szimbolum / NH felbontas) */
#define TW      0.125       /* idozitesi metrika EMA */
#define AF      (1.0/16.0)  /* gyors koherencia-EMA */
#define AS      (1.0/48.0)  /* lassu koherencia-EMA (csendkapu zarasahoz) */
#define AFC_MU  0.06        /* AFC hurokerosites szimbolumonkent */
#define AFC_LOCK 0.35       /* az AFC csak ennel nagyobb koherenciaval frissit */
#define MAXLEN  12
#define PK_DECAY 0.9995     /* a csucsszint lecsengese szimbolumonkent */
#ifndef SNR_CLOSE
#define SNR_CLOSE 10.0      /* jel/zaj teljesitmenyarany (a 31 Hz-es savban) ez alatt = nincs adas (10 dB) */
#endif
#ifndef LOW_N
#define LOW_N 10            /* ennyi egymas utani szimbolumig (~0.3 s) kell alacsonynak lennie */
#endif
#ifndef AFC_RESET_SYMS
#define AFC_RESET_SYMS 64   /* ennyi egymas utani zart szimbolum (~2 s) utan az AFC visszaall a beallitott frekvenciara */
#endif
#define REF_OFF_HZ 100.0    /* zaj-referencia: a vivotol ennyi Hz-re, mindket oldalon */
#ifndef OPEN_DWELL
#define OPEN_DWELL 8        /* ennyi egymas utani szimbolumon at kell cf > nyitasi kuszob (~0.26 s) */
#endif

static int vt_ready = 0;
static unsigned char enc_len[128];
static unsigned      enc_val[128];

void psk31_init(void)
{
    if (vt_ready) return;
    NV = 0;
    build_varicode();
    memset(enc_len, 0, sizeof enc_len);
    for (int i = 0; i < NV; i++) {
        unsigned char c = (unsigned char)VT[i].ch;
        if (c < 128) { enc_len[c] = (unsigned char)VT[i].len; enc_val[c] = VT[i].val; }
    }
    vt_ready = 1;
}

static char vlookup(int len, unsigned val)
{
    for (int i = 0; i < NV; i++)
        if (VT[i].len == len && VT[i].val == val) return VT[i].ch;
    return 0;
}

/* ------------------------------- ENKODER ------------------------------- */
#define ENC_Q 2048

struct psk31_enc {
    int    sr;
    double Tf;
    double f, w, ph;        /* vivo */
    double amp, gain;       /* kimeneti amplitudo, es a ki/be kapcsolas rampja */
    int    tx_on;
    double sp, dsp;         /* szimbolumfazis 0..1, es lepese mintankent */
    int    prev, cur;       /* +1 / -1 fazisallapot */
    unsigned char q[ENC_Q]; int qh, qn;
    int hold;                    /* 1: a sor tartalmat nem kezdi el kuldeni (uresjarat)*/
    unsigned long consumed;      /* a sorbol kivett (elkuldott vagy eldobott) karakterek szama */
    unsigned cval; int clen, cpos;
    int    gap;
};

psk31_enc *psk31_enc_new(int sr, double f)
{
    psk31_init();
    psk31_enc *e = (psk31_enc*)calloc(1, sizeof *e);
    if (!e) return NULL;
    e->sr = sr; e->Tf = (double)sr / PSK31_BAUD;
    e->amp = 0.5; e->tx_on = 1; e->gain = 0.0;
    e->prev = e->cur = 1;
    e->sp = 1.0; e->dsp = PSK31_BAUD / (double)sr;
    psk31_enc_set_freq(e, f);
    return e;
}
void psk31_enc_free(psk31_enc *e) { free(e); }
void psk31_enc_set_freq(psk31_enc *e, double hz)
{
    e->f = hz; e->w = 2.0 * M_PI * hz / (double)e->sr;
}
void psk31_enc_set_amplitude(psk31_enc *e, double a)
{
    if (a < 0.0) a = 0.0;
    if (a > 1.0) a = 1.0;
    e->amp = a;
}
void psk31_enc_set_tx(psk31_enc *e, int on) { e->tx_on = on ? 1 : 0; }

int psk31_enc_put(psk31_enc *e, const char *text)
{
    int n = 0;
    for (; text && *text; text++) {
        unsigned char c = (unsigned char)*text;
        if (c >= 128 || !enc_len[c]) continue;       /* nem kodolhato */
        if (e->qn >= ENC_Q) break;
        e->q[(e->qh + e->qn) % ENC_Q] = c;
        e->qn++; n++;
    }
    return n;
}
void psk31_enc_hold(psk31_enc *e, int on) { e->hold = on ? 1 : 0; }
void psk31_enc_clear(psk31_enc *e)
{
    e->consumed += (unsigned long)e->qn;
    e->qn = 0; e->qh = 0; e->clen = e->cpos = 0; e->gap = 0;
}
unsigned long psk31_enc_consumed(const psk31_enc *e) { return e->consumed; }
int psk31_enc_busy(const psk31_enc *e) { return e->qn > 0 || e->clen > 0 || e->gap > 0; }

static int enc_next_bit(psk31_enc *e)
{
    if (e->cpos < e->clen) {
        int b = (int)((e->cval >> (e->clen - 1 - e->cpos)) & 1u);
        e->cpos++;
        if (e->cpos == e->clen) { e->clen = e->cpos = 0; e->gap = 2; }
        return b;
    }
    if (e->gap > 0) { e->gap--; return 0; }
    if (e->qn > 0 && !e->hold) {
        unsigned char c = e->q[e->qh];
        e->qh = (e->qh + 1) % ENC_Q; e->qn--; e->consumed++;
        e->cval = enc_val[c]; e->clen = enc_len[c]; e->cpos = 0;
        return enc_next_bit(e);
    }
    return 0;           /* uresjarat: fazisforditas */
}

void psk31_enc_process(psk31_enc *e, float *out, int n)
{
    const double ramp = 1.0 / e->Tf;
    for (int i = 0; i < n; i++) {
        if (e->tx_on) { e->gain += ramp; if (e->gain > 1.0) e->gain = 1.0; }
        else          { e->gain -= ramp; if (e->gain < 0.0) e->gain = 0.0; }
        if (!e->tx_on && e->gain <= 0.0) { out[i] = 0.0f; continue; }

        if (e->sp >= 1.0) {
            e->sp -= 1.0;
            e->prev = e->cur;
            if (!enc_next_bit(e)) e->cur = -e->cur;
        }
        double a = e->prev * (1.0 + cos(M_PI * e->sp)) * 0.5
                 + e->cur  * (1.0 - cos(M_PI * e->sp)) * 0.5;
        out[i] = (float)(e->amp * e->gain * a * sin(e->ph));
        e->ph += e->w; if (e->ph > 2.0 * M_PI) e->ph -= 2.0 * M_PI;
        e->sp += e->dsp;
    }
}

/* ------------------------------- DEKODER ------------------------------- */
typedef struct { int val, len, last, over; } VSt;
static void vs_reset(VSt *s) { s->val = 0; s->len = 0; s->last = 1; s->over = 0; }

/* 0 = semmi, 1 = ervenyes karakter (*ch), -1 = ervenytelen kodszo */
static int vfeed(VSt *s, int bit, char *ch)
{
    if (s->over) {                      /* hosszu 1-es sorozat: var a "00"-ra */
        if (bit == 0 && s->last == 0) vs_reset(s); else s->last = bit;
        return 0;
    }
    if (bit == 0 && s->last == 0) {     /* karakterhatar; val = kodszo + egy zaro 0 */
        int r = 0;
        if (s->len >= 2) {
            char c = vlookup(s->len - 1, ((unsigned)s->val) >> 1);
            if (c) { *ch = c; r = 1; } else r = -1;
        }
        vs_reset(s);
        return r;
    }
    /* minden kodszo 1-essel kezdodik: a karakter elotti "magányos" 0 (pl. paratlan
     * szamu uresjárati nulla utan) nem resze a kodnak */
    if (bit == 0 && s->len == 0) { s->last = 0; return 0; }
    s->val = ((s->val << 1) | bit) & 0xFFF;
    s->len++; s->last = bit;
    if (s->len > MAXLEN) { s->over = 1; s->val = 0; s->len = 0; }
    return 0;
}

struct psk31_dec {
    int    sr;
    double Tf, step;
    /* vivo es AFC */
    double f_set, f_afc, afc_range; int afc_on;
    double th, w;
    /* alulatereszto (3 kaszkad, 60 Hz) */
    double alpha, lpi[3], lpq[3];
    /* kumulativ osszeg-gyuru */
    long rmask; double *cI, *cQ; long N; double sI, sQ;
    /* zaj-referencia: ket keveroag a vivo +-REF_OFF_HZ korul */
    double *rcI[2], *rcQ[2]; double rsI[2], rsQ[2], rth[2], rlpi[2][3], rlpq[2][3];
    double pe, re;               /* jel- es zajteljesitmeny (EMA) */
    /* szimbolumora es idozitesi bank */
    double E, T[NH]; int hcur;
    /* koherencia (gyors/lassu) es szint */
    double c2r, c2i, cp, s2r, s2i, sp;
    double lvl, pk;             /* atlagszint; lassan csengo csucs (szintkapuhoz) */
    /* csendkapu */
    int open, dwell, low, closed_n, afc_reset; double sq_open, sq_close;
    /* varicode-dekoderek: normal es fordított polaritas */
    VSt vs[2]; double sc[2]; int act;
    /* fazisszkop: az utolso szimbolumpontok (donteshez elforgatva, effektiv amplitudora normalizalva) */
    float scx[PSK31_SCOPE_N], scy[PSK31_SCOPE_N]; int scn;
};

psk31_dec *psk31_dec_new(int sr, double f)
{
    psk31_init();
    if (sr < 4000) return NULL;
    psk31_dec *d = (psk31_dec*)calloc(1, sizeof *d);
    if (!d) return NULL;
    d->sr = sr; d->Tf = (double)sr / PSK31_BAUD; d->step = d->Tf / NH;
    d->alpha = 1.0 - exp(-2.0 * M_PI * 60.0 / (double)sr);
    long rs = 1; while ((double)rs < 8.0 * d->Tf) rs <<= 1;
    d->rmask = rs - 1;
    d->cI = (double*)calloc((size_t)rs, sizeof(double));
    d->cQ = (double*)calloc((size_t)rs, sizeof(double));
    for (int c = 0; c < 2; c++) {
        d->rcI[c] = (double*)calloc((size_t)rs, sizeof(double));
        d->rcQ[c] = (double*)calloc((size_t)rs, sizeof(double));
        if (!d->rcI[c] || !d->rcQ[c]) { psk31_dec_free(d); return NULL; }
    }
    if (!d->cI || !d->cQ) { psk31_dec_free(d); return NULL; }
    d->f_set = f; d->afc_on = 1; d->afc_range = 20.0;
    d->sq_open = 0.85; d->sq_close = 0.2; d->afc_reset = 1;
    psk31_dec_reset(d);
    return d;
}
void psk31_dec_free(psk31_dec *d)
{
    if (!d) return;
    free(d->cI); free(d->cQ);
    for (int c = 0; c < 2; c++) { free(d->rcI[c]); free(d->rcQ[c]); }
    free(d);
}
static void dec_update_w(psk31_dec *d)
{
    d->w = 2.0 * M_PI * (d->f_set + d->f_afc) / (double)d->sr;
}
void psk31_dec_reset(psk31_dec *d)
{
    memset(d->cI, 0, sizeof(double) * (size_t)(d->rmask + 1));
    memset(d->cQ, 0, sizeof(double) * (size_t)(d->rmask + 1));
    for (int c = 0; c < 2; c++) {
        memset(d->rcI[c], 0, sizeof(double) * (size_t)(d->rmask + 1));
        memset(d->rcQ[c], 0, sizeof(double) * (size_t)(d->rmask + 1));
        d->rsI[c] = d->rsQ[c] = d->rth[c] = 0.0;
        for (int i = 0; i < 3; i++) d->rlpi[c][i] = d->rlpq[c][i] = 0.0;
    }
    d->pe = d->re = 0.0;
    d->N = 0; d->sI = d->sQ = 0.0; d->th = 0.0; d->f_afc = 0.0;
    for (int i = 0; i < 3; i++) d->lpi[i] = d->lpq[i] = 0.0;
    d->E = 3.0 * d->Tf; d->hcur = NH / 2;
    for (int i = 0; i < NH; i++) d->T[i] = 0.0;
    d->c2r = d->c2i = d->cp = d->s2r = d->s2i = d->sp = 0.0;
    d->lvl = 0.0; d->pk = 0.0; d->open = 0; d->dwell = 0; d->low = 0; d->closed_n = 0;
    vs_reset(&d->vs[0]); vs_reset(&d->vs[1]);
    d->sc[0] = d->sc[1] = 0.0; d->act = 0; d->scn = 0;
    dec_update_w(d);
}
void psk31_dec_set_freq(psk31_dec *d, double hz) { d->f_set = hz; d->f_afc = 0.0; dec_update_w(d); }
void psk31_dec_set_afc(psk31_dec *d, int on, double range)
{
    d->afc_on = on ? 1 : 0; d->afc_range = range > 0.0 ? range : 0.0;
    if (!on) { d->f_afc = 0.0; dec_update_w(d); }
}
int psk31_dec_scope(const psk31_dec *d, float *iq, int max)
{
    int n = d->scn < PSK31_SCOPE_N ? d->scn : PSK31_SCOPE_N; if (n > max) n = max;
    for (int k = 0; k < n; k++) { int i = (d->scn - n + k) % PSK31_SCOPE_N; iq[2 * k] = d->scx[i]; iq[2 * k + 1] = d->scy[i]; }
    return n;
}
void psk31_dec_set_afc_reset(psk31_dec *d, int on) { d->afc_reset = on ? 1 : 0; }
void psk31_dec_set_squelch(psk31_dec *d, double o, double c) { d->sq_open = o; d->sq_close = c; }

void psk31_dec_status(const psk31_dec *d, psk31_status *st)
{
    st->freq_hz = d->f_set + d->f_afc;
    st->coherence = d->cp > 0.0 ? hypot(d->c2r, d->c2i) / d->cp : 0.0;
    st->squelch_open = d->open;
    st->inverted = d->act;
    st->level = d->lvl;
}

static inline void dwin(const psk31_dec *d, double end, double *zr, double *zi)
{
    long b = (long)floor(end + 0.5), a = (long)floor(end - d->Tf + 0.5);
    *zr = d->cI[b & d->rmask] - d->cI[a & d->rmask];
    *zi = d->cQ[b & d->rmask] - d->cQ[a & d->rmask];
}

static void dec_symbol(psk31_dec *d, char *out, int outmax, int *nout)
{
    double dr[NH], di[NH], pa[NH];
    for (int h = 0; h < NH; h++) {
        double end = d->E + (double)(h - NH / 2) * d->step;
        double ar, ai, br, bi;
        dwin(d, end, &ar, &ai);
        dwin(d, end - d->Tf, &br, &bi);
        dr[h] = ar * br + ai * bi;           /* z_k * conj(z_k-1) */
        di[h] = ai * br - ar * bi;
        pa[h] = ar * ar + ai * ai;
        d->T[h] += TW * (pa[h] - d->T[h]);   /* idozitesi metrika: ablak-energia */
    }
    int hm = 0;
    for (int h = 1; h < NH; h++) if (d->T[h] > d->T[hm]) hm = h;
    if (d->T[d->hcur] <= 0.0 || d->T[hm] > 1.15 * d->T[d->hcur]) d->hcur = hm;
    int h = d->hcur;
    double xr = dr[h], xi = di[h], pw = xr * xr + xi * xi;

    d->lvl += 0.05 * (sqrt(pa[h]) / d->Tf - d->lvl);

    /* dontes: a maradek-forgatas becslesevel elforgatva */
    double thv = 0.5 * atan2(d->c2i, d->c2r);
    int bit = (xr * cos(thv) + xi * sin(thv)) > 0.0;
    { double nrm = sqrt(d->cp) + 1e-12, I = xr * cos(thv) + xi * sin(thv), Q = -xr * sin(thv) + xi * cos(thv);
      d->scx[d->scn % PSK31_SCOPE_N] = (float)(I / nrm); d->scy[d->scn % PSK31_SCOPE_N] = (float)(Q / nrm); d->scn++; }

    /* koherencia: d^2 EMA (a fazis 2*theta, igy a polaritasra ervenytelen) */
    double q2r = xr * xr - xi * xi, q2i = 2.0 * xr * xi;
    d->c2r += AF * (q2r - d->c2r); d->c2i += AF * (q2i - d->c2i); d->cp += AF * (pw - d->cp);
    d->s2r += AS * (q2r - d->s2r); d->s2i += AS * (q2i - d->s2i); d->sp += AS * (pw - d->sp);
    double cf = d->cp > 0.0 ? hypot(d->c2r, d->c2i) / d->cp : 0.0;
    double cs = d->sp > 0.0 ? hypot(d->s2r, d->s2i) / d->sp : 0.0;

    /* csendkapu hiszterezissel: nyit a gyors, zar a lassu koherenciara */
    d->dwell = (cf > d->sq_open) ? d->dwell + 1 : 0;
    if (!d->open && d->dwell >= OPEN_DWELL && d->low == 0) {
        d->open = 1; vs_reset(&d->vs[0]); vs_reset(&d->vs[1]);
    } else if (d->open && cs < d->sq_close) {
        d->open = 0; d->dwell = 0; vs_reset(&d->vs[0]); vs_reset(&d->vs[1]);
    }

    /* hosszabb zart allapot utan (adas vege) az AFC visszaall a beallitott (kattintott)
     * frekvenciara; rovid zaras (fading) alatt a kovetes megmarad */
    if (d->open) d->closed_n = 0;
    else if (d->afc_reset && d->closed_n < AFC_RESET_SYMS && ++d->closed_n == AFC_RESET_SYMS && d->f_afc != 0.0) {
        d->f_afc = 0.0; dec_update_w(d);
        d->c2r = d->c2i = d->s2r = d->s2i = 0.0;
    }

    /* AFC: a keverofrekvenciat a maradek-forgatas fele tolja; az EMA-k fazisat
     * a valtozassal kompenzaljuk, igy a hurok stabil marad */
    /* zart squelch mellett az AFC a zajon bolyongana: csak nyitott squelchnel, vagy ha a jel
     * egyertelmuen koherens (nyitasi kuszob felett) kovetunk */
    if (d->afc_on && cf > (d->open ? AFC_LOCK : d->sq_open) && pw > 0.0) {
        double err = 0.5 * atan2(d->c2i, d->c2r);               /* rad / szimbolum */
        double df  = AFC_MU * err * PSK31_BAUD / (2.0 * M_PI);  /* Hz */
        double nf  = d->f_afc + df;
        if (nf >  d->afc_range) nf =  d->afc_range;
        if (nf < -d->afc_range) nf = -d->afc_range;
        df = nf - d->f_afc;
        d->f_afc = nf; dec_update_w(d);
        double dth = 2.0 * M_PI * df / PSK31_BAUD;
        double cr = cos(2.0 * dth), sr_ = -sin(2.0 * dth), t;
        t = d->c2r * cr - d->c2i * sr_; d->c2i = d->c2r * sr_ + d->c2i * cr; d->c2r = t;
        t = d->s2r * cr - d->s2i * sr_; d->s2i = d->s2r * sr_ + d->s2i * cr; d->s2r = t;
    }

    /* szintkapu: ha az ablak-energia a lassan csengo csucs 3%-a ala esik (az adas
     * vege, a szuro lecsengese), a bitek ertelmetlenek: nem dekodolunk */
    double cur = sqrt(pa[h]) / d->Tf;
    d->pk = cur > d->pk ? cur : d->pk * PK_DECAY;
    int gated = cur < 0.03 * d->pk;
    if (gated) { vs_reset(&d->vs[0]); vs_reset(&d->vs[1]); }
    /* szintalapu zaras: a keskenysavu zaj szimbolumrol szimbolumra korrelalt, ezert a
     * koherencia-meroje jel nelkul is magas lehet; az adas megszunteset a szint esese mutatja */
    double rp[2];
    for (int c2 = 0; c2 < 2; c2++) {
        double endr = d->E + (double)(h - NH / 2) * d->step;
        long bb = (long)floor(endr + 0.5), aa = (long)floor(endr - d->Tf + 0.5);
        double zr = d->rcI[c2][bb & d->rmask] - d->rcI[c2][aa & d->rmask];
        double zi = d->rcQ[c2][bb & d->rmask] - d->rcQ[c2][aa & d->rmask];
        rp[c2] = zr * zr + zi * zi;
    }
    d->pe += 0.15 * (pa[h] - d->pe);
    d->re += 0.15 * ((rp[0] < rp[1] ? rp[0] : rp[1]) - d->re);
    int weak = d->pe < SNR_CLOSE * d->re;
    d->low = weak ? d->low + 1 : 0;
    if (d->open && d->low >= LOW_N) {
        d->open = 0; d->dwell = 0; vs_reset(&d->vs[0]); vs_reset(&d->vs[1]);
    }

    /* varicode: mindket polaritas, a tobb valid karaktert adó nyer */
    if (d->open && !gated) {
        for (int p = 0; p < 2; p++) {
            char ch = 0;
            int r = vfeed(&d->vs[p], p == 0 ? bit : !bit, &ch);
            if (r != 0) {
                d->sc[p] = d->sc[p] * 0.97 + (r > 0 ? 1.0 : -1.5);
                if (r > 0 && p == d->act && *nout < outmax) out[(*nout)++] = ch;
            }
        }
        if (d->sc[1 - d->act] > d->sc[d->act] + 4.0 && d->sc[1 - d->act] > 2.0) d->act = 1 - d->act;
    }

    /* az idozitesi bank ujrakozepezese, ha a legjobb hipotezis a szelere sodrodott */
    if (d->hcur < NH / 4 || d->hcur >= 3 * NH / 4) {
        int sh = d->hcur - NH / 2;
        double nt[NH];
        for (int k = 0; k < NH; k++) {
            int src = k + sh, ok = 1;
            if (src < 0) { src = 0; ok = 0; }
            if (src >= NH) { src = NH - 1; ok = 0; }
            nt[k] = d->T[src] * (ok ? 1.0 : 0.5);
        }
        memcpy(d->T, nt, sizeof nt);
        d->E += (double)sh * d->step;
        d->hcur = NH / 2;
    }
    d->E += d->Tf;
}

int psk31_dec_process(psk31_dec *d, const float *in, int n, char *out, int outmax)
{
    int nout = 0;
    const double ahead = (double)(NH / 2 - 1) * d->step;
    for (int i = 0; i < n; i++) {
        double c = cos(d->th), s = sin(d->th);
        double xi = (double)in[i] * c, xq = -(double)in[i] * s;
        d->th += d->w;
        if (d->th > 2.0 * M_PI) d->th -= 2.0 * M_PI; else if (d->th < 0.0) d->th += 2.0 * M_PI;
        for (int st = 0; st < 3; st++) {
            d->lpi[st] += d->alpha * (xi - d->lpi[st]); xi = d->lpi[st];
            d->lpq[st] += d->alpha * (xq - d->lpq[st]); xq = d->lpq[st];
        }
        for (int c2 = 0; c2 < 2; c2++) {
            double rw = d->w + (c2 ? -1.0 : 1.0) * 2.0 * M_PI * REF_OFF_HZ / (double)d->sr;
            double ri = (double)in[i] * cos(d->rth[c2]), rq = -(double)in[i] * sin(d->rth[c2]);
            d->rth[c2] += rw;
            if (d->rth[c2] > 2.0 * M_PI) d->rth[c2] -= 2.0 * M_PI; else if (d->rth[c2] < 0.0) d->rth[c2] += 2.0 * M_PI;
            for (int st = 0; st < 3; st++) {
                d->rlpi[c2][st] += d->alpha * (ri - d->rlpi[c2][st]); ri = d->rlpi[c2][st];
                d->rlpq[c2][st] += d->alpha * (rq - d->rlpq[c2][st]); rq = d->rlpq[c2][st];
            }
            d->rsI[c2] += ri; d->rsQ[c2] += rq;
        }
        d->N++; d->sI += xi; d->sQ += xq;
        d->cI[d->N & d->rmask] = d->sI; d->cQ[d->N & d->rmask] = d->sQ;
        for (int c2 = 0; c2 < 2; c2++) { d->rcI[c2][d->N & d->rmask] = d->rsI[c2]; d->rcQ[c2][d->N & d->rmask] = d->rsQ[c2]; }
        while ((long)floor(d->E + ahead + 0.5) <= d->N) dec_symbol(d, out, outmax, &nout);
    }
    return nout;
}
