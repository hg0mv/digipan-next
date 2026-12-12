/* DigiPan Next - Copyright (C) 2026 the DigiPan Next authors
 * GPL-3.0-or-later, see LICENSE.
 * alsa_win.c - ALSA PCM subset on WinMM. See alsa_win.h. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdint.h>
#include "alsa_win.h"

#define NBUF 8
struct _snd_pcm_hw_params { unsigned rate, channels; snd_pcm_uframes_t period, buffer; };
struct _snd_pcm {
    snd_pcm_stream_t stream; int dev; char name[128];
    HWAVEIN hin; HWAVEOUT hout; HANDLE ev; int opened, started;
    unsigned rate, channels, period;
    WAVEHDR hdr[NBUF]; int16_t *mem[NBUF]; int nbuf;
    int rd_buf, rd_off;                 /* capture: buffer being read and the offset in it */
    int wr_buf, wr_fill;                /* playback: buffer being filled and its fill level */
    /* test hooks: DIGIPAN_TEST_RAW_IN / DIGIPAN_TEST_RAW_OUT replace the sound card by raw s16 8 kHz files */
    FILE *raw; double t0; long raw_frames;
};

static int g_nin = -1; static char g_in[40][48];
static void scan_inputs(void) {
    if (g_nin >= 0) return;
    int n = (int)waveInGetNumDevs(); if (n > 38) n = 38;
    g_nin = 0;
    for (int i = 0; i < n; i++) {
        WAVEINCAPSA c; if (waveInGetDevCapsA((UINT)i, &c, sizeof c) != MMSYSERR_NOERROR) continue;
        char nm[48]; snprintf(nm, sizeof nm, "%.40s", c.szPname);
        int dup = 0; for (int k = 0; k < g_nin; k++) if (!strncmp(g_in[k], nm, strlen(nm)) && (g_in[k][strlen(nm)] == 0 || g_in[k][strlen(nm)] == '#' )) dup++;
        if (dup) snprintf(g_in[g_nin], sizeof g_in[0], "%.36s #%d", nm, dup + 1); else snprintf(g_in[g_nin], sizeof g_in[0], "%s", nm);
        g_nin++;
    }
}
int aw_input_count(void) { scan_inputs(); return g_nin; }
const char *aw_input_name(int i) { scan_inputs(); return (i >= 0 && i < g_nin) ? g_in[i] : ""; }
/* real WinMM index of the i-th listed input (devices that fail the caps query are skipped in the list) */
static int input_devid(const char *name) {
    if (!name || !*name || !strcmp(name, "default")) return (int)WAVE_MAPPER;
    scan_inputs();
    int n = (int)waveInGetNumDevs(), k = 0;
    for (int i = 0; i < n && k < g_nin; i++) {
        WAVEINCAPSA c; if (waveInGetDevCapsA((UINT)i, &c, sizeof c) != MMSYSERR_NOERROR) continue;
        if (!strcmp(g_in[k], name)) return i;
        k++;
    }
    return (int)WAVE_MAPPER;
}
/* "Microphone (USB Audio CODEC)" -> "USB Audio CODEC" (text of the last parentheses); the matching output is
   "Speakers (USB Audio CODEC)". Windows cuts names to 31 characters, so compare a common prefix only. */
static int paren_text(const char *s, char *out, size_t n) {
    const char *a = strrchr(s, '('); if (!a) return 0;
    a++; size_t l = strcspn(a, ")"); if (l >= n) l = n - 1; memcpy(out, a, l); out[l] = 0; return l > 0;
}
/* Playback devices, listed like the inputs ("#2" for a repeated name). */
static int g_nout = -1; static char g_out[40][48];
static void scan_outputs(void) {
    if (g_nout >= 0) return;
    int n = (int)waveOutGetNumDevs(); if (n > 38) n = 38;
    g_nout = 0;
    for (int i = 0; i < n; i++) {
        WAVEOUTCAPSA c; if (waveOutGetDevCapsA((UINT)i, &c, sizeof c) != MMSYSERR_NOERROR) continue;
        char nm[48]; snprintf(nm, sizeof nm, "%.40s", c.szPname);
        int dup = 0; for (int k = 0; k < g_nout; k++) if (!strncmp(g_out[k], nm, strlen(nm)) && (g_out[k][strlen(nm)] == 0 || g_out[k][strlen(nm)] == '#' )) dup++;
        if (dup) snprintf(g_out[g_nout], sizeof g_out[0], "%.36s #%d", nm, dup + 1); else snprintf(g_out[g_nout], sizeof g_out[0], "%s", nm);
        g_nout++;
    }
}
int aw_output_count(void) { scan_outputs(); return g_nout; }
const char *aw_output_name(int i) { scan_outputs(); return (i >= 0 && i < g_nout) ? g_out[i] : ""; }
void aw_rescan(void) { g_nin = -1; g_nout = -1; }
/* name "out:<listed output name>": exactly that output, -3 if it is not connected now.
   Any other name is an input name: the output that belongs to it (DIGIPAN_TX_DEVICE, then the name in parentheses). */
static int output_devid(const char *in_name) {
    int n = (int)waveOutGetNumDevs();
    if (in_name && !strncmp(in_name, "out:", 4)) {
        scan_outputs();
        for (int i = 0, k = 0; i < n && k < g_nout; i++) {
            WAVEOUTCAPSA c; if (waveOutGetDevCapsA((UINT)i, &c, sizeof c) != MMSYSERR_NOERROR) continue;
            if (!strcmp(g_out[k], in_name + 4)) return i;
            k++;
        }
        return -3;                                   /* not -1: that is WAVE_MAPPER */
    }
    const char *ov = getenv("DIGIPAN_TX_DEVICE");
    if (ov && *ov) {
        for (int i = 0; i < n; i++) { WAVEOUTCAPSA c; if (waveOutGetDevCapsA((UINT)i, &c, sizeof c) == MMSYSERR_NOERROR && strstr(c.szPname, ov)) return i; }
    }
    char key[64];
    if (in_name && paren_text(in_name, key, sizeof key)) {
        size_t kl = strlen(key);
        for (int i = 0; i < n; i++) {
            WAVEOUTCAPSA c; if (waveOutGetDevCapsA((UINT)i, &c, sizeof c) != MMSYSERR_NOERROR) continue;
            char ok[64]; if (!paren_text(c.szPname, ok, sizeof ok)) continue;
            size_t m = strlen(ok) < kl ? strlen(ok) : kl;
            if (m >= 6 && !strncmp(ok, key, m)) return i;
        }
    }
    return (int)WAVE_MAPPER;
}
static double now_s(void) { LARGE_INTEGER f, t; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t); return (double)t.QuadPart / (double)f.QuadPart; }

int snd_pcm_open(snd_pcm_t **pp, const char *name, snd_pcm_stream_t stream, int mode) {
    (void)mode;
    snd_pcm_t *p = calloc(1, sizeof *p); if (!p) return -ENOMEM;
    p->stream = stream; snprintf(p->name, sizeof p->name, "%s", name ? name : "default");
    p->ev = CreateEventA(NULL, FALSE, FALSE, NULL);
    const char *rawenv = getenv(stream == SND_PCM_STREAM_CAPTURE ? "DIGIPAN_TEST_RAW_IN" : "DIGIPAN_TEST_RAW_OUT");
    if (rawenv && *rawenv) {
        p->raw = fopen(rawenv, stream == SND_PCM_STREAM_CAPTURE ? "rb" : "wb");
        if (!p->raw) { CloseHandle(p->ev); free(p); return -ENOENT; }
        p->dev = -2;
    } else p->dev = stream == SND_PCM_STREAM_CAPTURE ? input_devid(p->name) : output_devid(p->name);
    if (p->dev == -3) { CloseHandle(p->ev); free(p); return -ENXIO; }       /* the chosen output is not connected */
    if (!p->raw) {
        UINT n = stream == SND_PCM_STREAM_CAPTURE ? waveInGetNumDevs() : waveOutGetNumDevs();
        if (n == 0) { CloseHandle(p->ev); free(p); return -ENODEV; }
    }
    *pp = p; return 0;
}
size_t snd_pcm_hw_params_sizeof(void) { return sizeof(struct _snd_pcm_hw_params); }
int snd_pcm_hw_params_any(snd_pcm_t *p, snd_pcm_hw_params_t *h) { (void)p; memset(h, 0, sizeof *h); h->rate = 8000; h->channels = 1; h->period = 512; h->buffer = 2048; return 0; }
int snd_pcm_hw_params_set_access(snd_pcm_t *p, snd_pcm_hw_params_t *h, snd_pcm_access_t a) { (void)p; (void)h; (void)a; return 0; }
int snd_pcm_hw_params_set_format(snd_pcm_t *p, snd_pcm_hw_params_t *h, snd_pcm_format_t f) { (void)p; (void)h; (void)f; return 0; }
int snd_pcm_hw_params_set_rate_near(snd_pcm_t *p, snd_pcm_hw_params_t *h, unsigned int *r, int *d) { (void)p; (void)d; h->rate = *r; return 0; }
int snd_pcm_hw_params_set_channels(snd_pcm_t *p, snd_pcm_hw_params_t *h, unsigned int c) { (void)p; h->channels = c; return 0; }
int snd_pcm_hw_params_set_period_size_near(snd_pcm_t *p, snd_pcm_hw_params_t *h, snd_pcm_uframes_t *s, int *d) { (void)p; (void)d; h->period = *s; return 0; }
int snd_pcm_hw_params_set_buffer_size_near(snd_pcm_t *p, snd_pcm_hw_params_t *h, snd_pcm_uframes_t *s) { (void)p; h->buffer = *s; return 0; }

const char *snd_strerror(int e) {
    switch (-e) {
    case ENODEV: return "no sound device found";
    case ENXIO: return "output not connected";
    case ENOENT: return "test file not found";
    case EIO: return "sound device error (is another program using it?)";
    case EPIPE: return "sound buffer underrun";
    case ENOMEM: return "out of memory";
    default: return "sound error";
    }
}
int snd_pcm_hw_params(snd_pcm_t *p, snd_pcm_hw_params_t *h) {
    p->rate = h->rate; p->channels = h->channels ? h->channels : 1; p->period = h->period ? (unsigned)h->period : 512; p->nbuf = NBUF;
    if (p->raw) { p->opened = 1; return 0; }
    WAVEFORMATEX f; memset(&f, 0, sizeof f);
    f.wFormatTag = WAVE_FORMAT_PCM; f.nChannels = (WORD)p->channels; f.nSamplesPerSec = p->rate; f.wBitsPerSample = 16;
    f.nBlockAlign = (WORD)(f.nChannels * 2); f.nAvgBytesPerSec = f.nSamplesPerSec * f.nBlockAlign;
    MMRESULT r;
    if (p->stream == SND_PCM_STREAM_CAPTURE) r = waveInOpen(&p->hin, (UINT)p->dev, &f, (DWORD_PTR)p->ev, 0, CALLBACK_EVENT);
    else r = waveOutOpen(&p->hout, (UINT)p->dev, &f, (DWORD_PTR)p->ev, 0, CALLBACK_EVENT);
    if (r != MMSYSERR_NOERROR) return -EIO;
    p->opened = 1;
    for (int i = 0; i < p->nbuf; i++) {
        p->mem[i] = calloc(p->period * p->channels, sizeof(int16_t)); if (!p->mem[i]) return -ENOMEM;
        WAVEHDR *w = &p->hdr[i]; memset(w, 0, sizeof *w);
        w->lpData = (LPSTR)p->mem[i]; w->dwBufferLength = p->period * p->channels * 2;
        if (p->stream == SND_PCM_STREAM_CAPTURE) { waveInPrepareHeader(p->hin, w, sizeof *w); waveInAddBuffer(p->hin, w, sizeof *w); }
        else waveOutPrepareHeader(p->hout, w, sizeof *w);
    }
    return 0;
}
int snd_pcm_prepare(snd_pcm_t *p) { p->rd_buf = p->rd_off = 0; p->wr_buf = p->wr_fill = 0; return 0; }
snd_pcm_state_t snd_pcm_state(snd_pcm_t *p) { return p->started ? SND_PCM_STATE_RUNNING : SND_PCM_STATE_PREPARED; }
int snd_pcm_start(snd_pcm_t *p) {
    if (p->started) return 0;
    if (p->raw) { p->t0 = now_s(); p->raw_frames = 0; p->started = 1; return 0; }
    if (p->stream == SND_PCM_STREAM_CAPTURE && waveInStart(p->hin) != MMSYSERR_NOERROR) return -EIO;
    p->started = 1; return 0;
}
int snd_pcm_recover(snd_pcm_t *p, int err, int silent) { (void)err; (void)silent; if (p->opened && !p->started) snd_pcm_start(p); return 0; }

static int cap_ready(snd_pcm_t *p) { return (p->hdr[p->rd_buf].dwFlags & WHDR_DONE) != 0; }
int snd_pcm_wait(snd_pcm_t *p, int timeout) {
    if (p->raw) {
        double need = (p->t0 + (double)(p->raw_frames + 128) / (double)p->rate) - now_s();
        if (need > 0) { int ms = (int)(need * 1000.0) + 1; if (ms > timeout) { Sleep((DWORD)timeout); return 0; } Sleep((DWORD)ms); }
        return 1;
    }
    if (cap_ready(p)) return 1;
    WaitForSingleObject(p->ev, (DWORD)timeout);
    return cap_ready(p) ? 1 : 0;
}
snd_pcm_sframes_t snd_pcm_readi(snd_pcm_t *p, void *buf, snd_pcm_uframes_t size) {
    int16_t *out = buf; long got = 0;
    if (p->raw) {
        long avail = (long)((now_s() - p->t0) * (double)p->rate) - p->raw_frames;
        if (avail > (long)size) avail = (long)size;
        if (avail < 0) avail = 0;
        size_t n = fread(out, 2, (size_t)avail, p->raw);
        if (n < (size_t)avail) memset(out + n, 0, ((size_t)avail - n) * 2);         /* end of file: silence */
        p->raw_frames += avail; return avail;
    }
    if (!p->started) snd_pcm_start(p);
    while (got < (long)size) {
        WAVEHDR *h = &p->hdr[p->rd_buf];
        if (!(h->dwFlags & WHDR_DONE)) { if (got > 0) break; if (WaitForSingleObject(p->ev, 200) != WAIT_OBJECT_0 && !cap_ready(p)) break; continue; }
        long have = (long)(h->dwBytesRecorded / 2) - p->rd_off, take = have < (long)size - got ? have : (long)size - got;
        if (take > 0) { memcpy(out + got, p->mem[p->rd_buf] + p->rd_off, (size_t)take * 2); p->rd_off += (int)take; got += take; }
        if (p->rd_off >= (int)(h->dwBytesRecorded / 2)) {
            h->dwBytesRecorded = 0; h->dwFlags &= ~(DWORD)WHDR_DONE;
            waveInAddBuffer(p->hin, h, sizeof *h);
            p->rd_buf = (p->rd_buf + 1) % p->nbuf; p->rd_off = 0;
        }
    }
    return got;
}
snd_pcm_sframes_t snd_pcm_writei(snd_pcm_t *p, const void *buf, snd_pcm_uframes_t size) {
    const int16_t *in = buf; long done = 0;
    if (p->raw) {
        fwrite(in, 2, size, p->raw); fflush(p->raw);
        Sleep((DWORD)((double)size * 1000.0 / (double)p->rate)); return (snd_pcm_sframes_t)size;
    }
    DWORD t_end = GetTickCount() + 3000;
    while (done < (long)size) {
        WAVEHDR *h = &p->hdr[p->wr_buf];
        if (p->wr_fill == 0 && (h->dwFlags & WHDR_INQUEUE)) {
            if ((long)(t_end - GetTickCount()) <= 0) return -EIO;
            WaitForSingleObject(p->ev, 100); continue;
        }
        long room = (long)p->period - p->wr_fill, take = (long)size - done < room ? (long)size - done : room;
        memcpy(p->mem[p->wr_buf] + p->wr_fill, in + done, (size_t)take * 2);
        p->wr_fill += (int)take; done += take;
        if (p->wr_fill >= (int)p->period) {
            h->dwBufferLength = p->period * 2; waveOutWrite(p->hout, h, sizeof *h);
            p->wr_buf = (p->wr_buf + 1) % p->nbuf; p->wr_fill = 0;
        }
    }
    return done;
}
int snd_pcm_drain(snd_pcm_t *p) {
    if (p->raw) return 0;
    if (p->wr_fill > 0) {
        memset(p->mem[p->wr_buf] + p->wr_fill, 0, (size_t)((int)p->period - p->wr_fill) * 2);
        p->hdr[p->wr_buf].dwBufferLength = p->period * 2; waveOutWrite(p->hout, &p->hdr[p->wr_buf], sizeof(WAVEHDR));
        p->wr_buf = (p->wr_buf + 1) % p->nbuf; p->wr_fill = 0;
    }
    DWORD t_end = GetTickCount() + 8000;
    for (;;) {
        int busy = 0; for (int i = 0; i < p->nbuf; i++) if (p->hdr[i].dwFlags & WHDR_INQUEUE) busy = 1;
        if (!busy || (long)(t_end - GetTickCount()) <= 0) break;
        WaitForSingleObject(p->ev, 50);
    }
    Sleep(150);                                      /* the driver still holds the last few ms: do not drop the PTT on them */
    return 0;
}
int snd_pcm_drop(snd_pcm_t *p) {
    if (p->raw || !p->opened) return 0;
    if (p->stream == SND_PCM_STREAM_CAPTURE) { waveInStop(p->hin); waveInReset(p->hin); p->started = 0; }
    else { waveOutReset(p->hout); p->wr_fill = 0; }
    return 0;
}
int snd_pcm_close(snd_pcm_t *p) {
    if (!p) return 0;
    if (p->raw) fclose(p->raw);
    if (p->opened && !p->raw) {
        if (p->stream == SND_PCM_STREAM_CAPTURE) {
            waveInStop(p->hin); waveInReset(p->hin);
            for (int i = 0; i < p->nbuf; i++) waveInUnprepareHeader(p->hin, &p->hdr[i], sizeof(WAVEHDR));
            waveInClose(p->hin);
        } else {
            waveOutReset(p->hout);
            for (int i = 0; i < p->nbuf; i++) waveOutUnprepareHeader(p->hout, &p->hdr[i], sizeof(WAVEHDR));
            waveOutClose(p->hout);
        }
    }
    for (int i = 0; i < NBUF; i++) free(p->mem[i]);
    CloseHandle(p->ev); free(p); return 0;
}
