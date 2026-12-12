/* DigiPan Next - Copyright (C) 2026 the DigiPan Next authors
 * GPL-3.0-or-later, see LICENSE.
 *
 * alsa_win.h - the few ALSA PCM calls DigiPan Next uses, implemented on Windows WinMM (waveIn/waveOut).
 * Mono, signed 16 bit, 8000 Hz; Windows converts the sample rate of the sound device itself. */
#ifndef ALSA_WIN_H
#define ALSA_WIN_H
#include <stddef.h>
#include <malloc.h>
typedef struct _snd_pcm snd_pcm_t; typedef struct _snd_pcm_hw_params snd_pcm_hw_params_t;
typedef long snd_pcm_sframes_t; typedef unsigned long snd_pcm_uframes_t;
typedef enum { SND_PCM_STREAM_PLAYBACK, SND_PCM_STREAM_CAPTURE } snd_pcm_stream_t;
typedef enum { SND_PCM_ACCESS_RW_INTERLEAVED } snd_pcm_access_t;
typedef enum { SND_PCM_FORMAT_S16_LE } snd_pcm_format_t;
typedef enum { SND_PCM_STATE_OPEN, SND_PCM_STATE_SETUP, SND_PCM_STATE_PREPARED, SND_PCM_STATE_RUNNING } snd_pcm_state_t;
snd_pcm_state_t snd_pcm_state(snd_pcm_t *pcm); int snd_pcm_start(snd_pcm_t *pcm);
int snd_pcm_open(snd_pcm_t **pcm, const char *name, snd_pcm_stream_t stream, int mode);
int snd_pcm_close(snd_pcm_t *pcm); int snd_pcm_drop(snd_pcm_t *pcm); int snd_pcm_prepare(snd_pcm_t *pcm);
int snd_pcm_wait(snd_pcm_t *pcm, int timeout); int snd_pcm_recover(snd_pcm_t *pcm, int err, int silent);
snd_pcm_sframes_t snd_pcm_readi(snd_pcm_t *pcm, void *buffer, snd_pcm_uframes_t size);
const char *snd_strerror(int errnum); size_t snd_pcm_hw_params_sizeof(void);
#define snd_pcm_hw_params_alloca(ptr) do { *(ptr) = (snd_pcm_hw_params_t *)alloca(snd_pcm_hw_params_sizeof()); } while (0)
int snd_pcm_hw_params_any(snd_pcm_t *, snd_pcm_hw_params_t *);
int snd_pcm_hw_params_set_access(snd_pcm_t *, snd_pcm_hw_params_t *, snd_pcm_access_t);
int snd_pcm_hw_params_set_format(snd_pcm_t *, snd_pcm_hw_params_t *, snd_pcm_format_t);
int snd_pcm_hw_params_set_rate_near(snd_pcm_t *, snd_pcm_hw_params_t *, unsigned int *, int *);
int snd_pcm_hw_params_set_channels(snd_pcm_t *, snd_pcm_hw_params_t *, unsigned int);
int snd_pcm_hw_params_set_period_size_near(snd_pcm_t *, snd_pcm_hw_params_t *, snd_pcm_uframes_t *, int *);
int snd_pcm_hw_params_set_buffer_size_near(snd_pcm_t *, snd_pcm_hw_params_t *, snd_pcm_uframes_t *);
int snd_pcm_hw_params(snd_pcm_t *, snd_pcm_hw_params_t *);
snd_pcm_sframes_t snd_pcm_writei(snd_pcm_t *pcm, const void *buffer, snd_pcm_uframes_t size);
int snd_pcm_drain(snd_pcm_t *pcm);

/* Windows-only helpers: list of capture devices (names as Windows shows them, max 31 chars) */
int aw_input_count(void);
const char *aw_input_name(int i);
/* playback devices; open one for playback by the name "out:<name>" (exact match, fails if it is not connected) */
int aw_output_count(void);
const char *aw_output_name(int i);
void aw_rescan(void);   /* read the device lists again (USB sound card plugged in or out) */
#endif
