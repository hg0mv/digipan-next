/* DigiPan Next - Copyright (C) 2026 the DigiPan Next authors
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version. It is distributed WITHOUT ANY WARRANTY; see LICENSE. */
/* lookup.h - callsign lookup in the HamQTH callbook (https://www.hamqth.com, API v2). Free, needs a HamQTH account. */
#ifndef LOOKUP_H
#define LOOKUP_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { char name[48], qth[64], country[48], grid[12]; } hq_info;

/* user: the HamQTH login (callsign); secret: the password or an API key ("hqk_..."); call: the callsign to look up.
   Returns 1 = found (*out filled, text folded to plain ASCII), 0 = not in the callbook, -1 = error (err filled).
   Blocking (runs curl, up to ~30 s): call it from a worker thread. Not re-entrant. The password never appears on a
   command line (it goes through a private temporary curl config file that is deleted at once). Test hook: the
   environment variable DIGIPAN_HQ_BASE replaces https://www.hamqth.com. */
int hq_lookup(const char *user, const char *secret, const char *call, hq_info *out, char *err, size_t en);

/* UTF-8 -> plain ASCII in place (Győr -> Gyor, Ő -> O); characters that have no ASCII form are dropped. */
void hq_ascii(char *s);
#ifdef __cplusplus
}
#endif
#endif
