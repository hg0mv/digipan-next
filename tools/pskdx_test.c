/* DigiPan Next - Copyright (C) 2026 the DigiPan Next authors
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version. It is distributed WITHOUT ANY WARRANTY; see LICENSE. */
#include "pskdx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* pskdx_test enc MODE CARRIER "text" out.f32   |  dec MODE CARRIER in.f32 */
int main(int argc, char **argv) {
    if (argc < 5) return 1;
    int mode = atoi(argv[2]); double fc = atof(argv[3]);
    if (!strcmp(argv[1], "enc")) {
        pskdx_enc *e = pskdx_enc_new(mode, fc, 0.5); pskdx_enc_put(e, argv[4]);
        FILE *f = fopen(argv[5], "wb"); float buf[1024];
        int tail = 8000;
        while (1) { int a = pskdx_enc_process(e, buf, 1024); fwrite(buf, 4, 1024, f); if (!a && --tail < 0) break; if (!a) { tail = -1; break; } }
        fclose(f); return 0;
    }
    pskdx_dec *d = pskdx_dec_new(mode, fc);
    FILE *f = fopen(argv[4], "rb"); float buf[800]; char out[256]; size_t n;
    while ((n = fread(buf, 4, 800, f)) > 0) { int w = pskdx_dec_process(d, buf, (int)n, out, sizeof out); if (w) { fputs(out, stdout); fflush(stdout); } }
    pskdx_status st; pskdx_dec_status(d, &st);
    fprintf(stderr, "\nok=%d bad=%d locked=%d f=%.2f snr=%.1f\n", st.frames_ok, st.frames_bad, st.locked, st.freq_hz, st.snr_db);
    return 0;
}
