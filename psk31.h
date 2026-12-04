/* DigiPan Next - Copyright (C) 2026 the DigiPan Next authors
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version. It is distributed WITHOUT ANY WARRANTY; see LICENSE. */
/*
 * psk31.h - BPSK31 enkoder + folyamatos (streaming) dekoder, valos ideju hasznalatra.
 *
 * Szalbiztossag: egy peldanyt egyszerre csak egy szal hasznalhat (a hangbeviteli
 * szal a dekoderet, a lejatszo szal az enkodert). Hivd meg egyszer a psk31_init()-et
 * a szalak inditasa elott.
 */
#ifndef PSK31_H
#define PSK31_H

#ifdef __cplusplus
extern "C" {
#endif

#define PSK31_BAUD 31.25

void psk31_init(void);   /* varicode-tabla felepitese; tobbszor hivhato */

/* ------------------------------ ENKODER ------------------------------ */
typedef struct psk31_enc psk31_enc;

psk31_enc *psk31_enc_new(int samplerate, double carrier_hz);
void   psk31_enc_free(psk31_enc *e);
void   psk31_enc_set_freq(psk31_enc *e, double hz);        /* menet kozben is */
void   psk31_enc_set_amplitude(psk31_enc *e, double amp);  /* 0..1, alap 0.5 */
/* Szoveg sorba allitasa. Visszaadja a tenylegesen sorba tett karakterek szamat
 * (ha a sor megtelt, kevesebb). A varicode-ban nem szereplo karakter kimarad. */
int    psk31_enc_put(psk31_enc *e, const char *text);
/* Tartas: amig be van kapcsolva, a sorban levo szoveget nem kezdi el kuldeni, uresjaratot ad
 * (adas elejen ~1 s elozetes jel, hogy a vevok ra tudjanak szinkronizalni). */
void   psk31_enc_hold(psk31_enc *e, int on);
/* A sor azonnali uritese (adas megszakitasa); az eppen kodolt karakter is megszakad. */
void   psk31_enc_clear(psk31_enc *e);
/* A sorbol eddig kivett (elkuldott vagy eldobott) karakterek szama: a felulet ebbol
 * tudja, a begepelt szoveg melyik resze ment mar ki. */
unsigned long psk31_enc_consumed(const psk31_enc *e);
/* 1, ha meg van sorban vagy kuldes alatt levo karakter. */
int    psk31_enc_busy(const psk31_enc *e);
/* Adas ki/be. Kikapcsolt allapotban a kimenet csend (a jel egy szimbolumnyi
 * ido alatt halkul el), a sor nem fogy. Alapertelmezett: be. */
void   psk31_enc_set_tx(psk31_enc *e, int on);
/* n db float mintat general [-1,1] tartomanyban. Ures sor eseten uresjarati
 * (fazisforditgato) jelet ad, ez a PSK31 szabvanyos "idle"-je. */
void   psk31_enc_process(psk31_enc *e, float *out, int n);

/* ------------------------------ DEKODER ------------------------------ */
typedef struct psk31_dec psk31_dec;

typedef struct {
    double freq_hz;      /* aktualis keverofrekvencia (AFC-vel egyutt) */
    double coherence;    /* 0..1, a BPSK-jel "tisztasaga" */
    int    squelch_open; /* 1, ha eppen dekodol */
    int    inverted;     /* 1, ha a polaritas-detektor fordított vételt talalt */
    double level;        /* atlagos jelamplitudo (kb. a bemenet amplitudoja) */
} psk31_status;

psk31_dec *psk31_dec_new(int samplerate, double carrier_hz);
void   psk31_dec_free(psk31_dec *d);
void   psk31_dec_reset(psk31_dec *d);                  /* teljes allapot nullazasa */
void   psk31_dec_set_freq(psk31_dec *d, double hz);    /* vizeses-kattintas; AFC nullazodik */
void   psk31_dec_set_afc(psk31_dec *d, int on, double range_hz);  /* alap: be, +-20 Hz */
/* Ha be van kapcsolva (alap), az AFC a squelch ~2 s-os megszakitas nelkuli zarasa utan
 * visszaall a psk31_dec_set_freq()-gel beallitott (kattintott) frekvenciara.
 * Kikapcsolva az AFC megtartja az utolso adas frekvenciajat. */
void   psk31_dec_set_afc_reset(psk31_dec *d, int on);
void   psk31_dec_set_squelch(psk31_dec *d, double open_thr, double close_thr); /* alap 0.85/0.2; a nyitashoz 8 egymas utani szimbolum kell */
/* Mintak beadasa (float, [-1,1], mono). A dekodolt karaktereket az out puffer
 * elejere irja, legfeljebb outmax darabot, es visszaadja a szamukat. Egy
 * hangblokk (pl. 512 minta) legfeljebb nehany karaktert ad, 64 elem bohoven elég. */
int    psk31_dec_process(psk31_dec *d, const float *in, int n, char *out, int outmax);
void   psk31_dec_status(const psk31_dec *d, psk31_status *st);
/* Fazisszkop: az utolso (legfeljebb PSK31_SCOPE_N) szimbolum dontesi pontja, a legregebbi elol, (I,Q) parokban,
 * az effektiv amplitudora normalizalva. Tiszta BPSK-nal ket pont-felho (+-1, 0). Visszaadja a pontok szamat. */
#define PSK31_SCOPE_N 48
int    psk31_dec_scope(const psk31_dec *d, float *iq, int max);

#ifdef __cplusplus
}
#endif
#endif
