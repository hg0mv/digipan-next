/* DigiPan Next - Copyright (C) 2026 the DigiPan Next authors
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version. It is distributed WITHOUT ANY WARRANTY; see LICENSE. */
/* PSK Reporter support: reception report upload (UDP/IPFIX) and "who heard me" query (HTTP via curl). */
#ifndef PSKREP_H
#define PSKREP_H
#include <stddef.h>
#include <stdint.h>
#include <time.h>

typedef struct pskrep pskrep;
typedef struct { char call[24]; double freq_hz; int snr; char mode[12]; time_t t; } pskrep_spot;
typedef struct { char receiver[24]; char locator[10]; double freq_hz; time_t t; int snr; int has_snr; char mode[12]; } pskrep_hit;

pskrep *pskrep_new(const char *software);
void    pskrep_free(pskrep *r);
/* receiver station data; locator 4 or 6 characters, antenna may be empty */
void    pskrep_set_station(pskrep *r, const char *call, const char *locator, const char *antenna);
void    pskrep_set_enabled(pskrep *r, int on);        /* upload on/off (default off) */
void    pskrep_set_test(pskrep *r, int on);           /* reports flagged as test (informationSource 0x81), sent to report.pskreporter.info:4739 */
/* queue one heard station; returns 1 if queued, 0 if dropped (disabled, bad data or reported less than 10 min ago) */
int     pskrep_spot_add(pskrep *r, const char *call, double freq_hz, int snr_db, const char *mode);
/* statistics for the UI: queued spots, total spots sent, time of the last datagram (0 = none yet), last status text */
void    pskrep_stats(pskrep *r, int *queued, int *sent_total, time_t *last_send, char *status, size_t n);
/* builds one IPFIX datagram from up to n spots; returns its length (0 on error) and sets *used */
size_t  pskrep_build(const char *rxcall, const char *loc, const char *ant, const char *software, uint32_t domain, uint32_t seq,
                     const pskrep_spot *s, int n, int test, time_t now, uint8_t *buf, size_t cap, int *used);

/* who heard 'call' within the last 'minutes' minutes; blocking (runs curl); returns number of hits, -1 on error */
int     pskrep_heard(const char *call, int minutes, const char *contact, pskrep_hit *out, int max, char *err, size_t errn);
/* Maidenhead helpers */
int     pskrep_loc_valid(const char *loc);
int     pskrep_loc_ll(const char *loc, double *lat, double *lon);
double  pskrep_dist_km(double lat1, double lon1, double lat2, double lon2);
#endif
