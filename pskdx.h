/* DigiPan Next - Copyright (C) 2026 the DigiPan Next authors
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version. It is distributed WITHOUT ANY WARRANTY; see LICENSE. */
/*
 * PskDX - weak-signal differential BPSK with FEC, interleaving and CRC.
 *
 *   modes:  PSKDX_FAST  15.625 baud   rate 1/3, K=9   about 5.2 bit/s   (~0.7 char/s)
 *           PSKDX_DEEP   7.8125 baud  rate 1/3, K=9   about 2.6 bit/s   (~0.35 char/s)
 *
 *   Signal: preamble (127 symbols) + frames; every frame = 32 sync symbols + 312 coded symbols
 *           carrying 12 characters (7 bit) and a 12 bit CRC.  Audio sample rate is 8000 Hz.
 *
 *   The decoder finds the signal by itself (frequency +-search, timing), no visible carrier is
 *   needed.  Compile: gcc -std=c11 -O2 -c pskdx.c   (link with -lm)
 */
#ifndef PSKDX_H
#define PSKDX_H
#ifdef __cplusplus
extern "C" {
#endif
enum { PSKDX_FAST = 0, PSKDX_DEEP = 1 };
#define PSKDX_RATE 8000
#define PSKDX_CHARS 12            /* characters per frame */

typedef struct pskdx_enc pskdx_enc;
typedef struct pskdx_dec pskdx_dec;

/* ---- encoder ---- */
pskdx_enc *pskdx_enc_new(int mode, double carrier_hz, double amplitude);
void   pskdx_enc_free(pskdx_enc *e);
void   pskdx_enc_set_freq(pskdx_enc *e, double hz);          /* takes effect at the next transmission */
int    pskdx_enc_put(pskdx_enc *e, const char *text);        /* queue text; returns characters accepted */
void   pskdx_enc_clear(pskdx_enc *e);                        /* drop queued text (a running frame is finished) */
int    pskdx_enc_busy(const pskdx_enc *e);                   /* 1 while text is queued or a transmission runs */
unsigned long pskdx_enc_consumed(const pskdx_enc *e);        /* characters taken into frames so far */
/* Fills n samples (silence when idle).  Returns 1 while a transmission is running. */
int    pskdx_enc_process(pskdx_enc *e, float *out, int n);
double pskdx_enc_seconds(int mode, int nchars);              /* air time for nchars characters */

/* ---- decoder ---- */
typedef struct {
    int    locked;         /* 1 = a signal is being decoded */
    double freq_hz;        /* carrier incl. the measured offset */
    double snr_db;         /* estimate, 2500 Hz reference bandwidth (valid while locked) */
    double rho;            /* detection strength of the last acquisition */
    int    frames_ok, frames_bad;
} pskdx_status;

pskdx_dec *pskdx_dec_new(int mode, double carrier_hz);
void   pskdx_dec_free(pskdx_dec *d);
void   pskdx_dec_reset(pskdx_dec *d);
void   pskdx_dec_set_freq(pskdx_dec *d, double hz);          /* centre of the search window */
void   pskdx_dec_set_search(pskdx_dec *d, double hz);        /* search +-hz around it (default 12, max 30) */
/* Feeds n samples; decoded text is appended to out (a lost frame gives "[?]").  Returns characters written. */
int    pskdx_dec_process(pskdx_dec *d, const float *in, int n, char *out, int outmax);
void   pskdx_dec_status(const pskdx_dec *d, pskdx_status *st);
#ifdef __cplusplus
}
#endif
#endif
