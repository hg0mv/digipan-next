/* DigiPan Next - Copyright (C) 2026 the DigiPan Next authors
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version. It is distributed WITHOUT ANY WARRANTY; see LICENSE. */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
/*
 * DigiPan Next - native X11 UI prototype
 * Build: gcc -std=c11 -Wall -Wextra -Wpedantic -O2 digipan_next_ui_stream.c psk31.c -o digipan_next_ui -lX11 -lasound -lpthread -lm
 *
 * This prototype implements the dark UI, clickable waterfall tuning,
 * visible PSK31 passband cursor, and a scrollable waterfall. Live ALSA capture feeds the streaming PSK31 decoder (psk31.c) directly from the capture thread.
 */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <io.h>
#include <direct.h>
#include <process.h>
#include <fcntl.h>
#include "xwin.h"
#include "alsa_win.h"
#include "winport.h"
#include <pthread.h>
#else
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/Xutil.h>
#include <alsa/asoundlib.h>
#include <alloca.h>
#include <pthread.h>
#endif
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#include <stdatomic.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdint.h>
#include "psk31.h"
#include "pskdx.h"
#include "pskrep.h"
#include "lookup.h"
#include "uiscale.h"
#include "txlevel.h"
#include "worldmap.h"
#include "scope.h"
#include "bandmenu.h"
#define DP_VERSION "0.7"
#include <errno.h>
#ifdef _WIN32
/* ---- Windows: map the few POSIX calls the program uses ---- */
#define MSG_NOSIGNAL 0
#define HOME_DIR() wp_home()
#define fsync _commit
#undef popen
#undef pclose
#define popen dp_popen
#define pclose dp_pclose
#define gmtime_r(t,r) (gmtime_s((r),(t))?NULL:(r))
#define localtime_r(t,r) (localtime_s((r),(t))?NULL:(r))
#define nanosleep(a,b) __extension__({ Sleep((DWORD)((a)->tv_sec*1000+(a)->tv_nsec/1000000)); 0; })
#define SIGHUP SIGTERM
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
#else
#define HOME_DIR() getenv("HOME")
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/wait.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <glob.h>
#include <strings.h>
#endif
#include <signal.h>
#include <ctype.h>

#define W0 1280
#define H0 820
#define WF_H 260
#define CTRL_H 42
#define TEXT_H 145
#define MIN_H 650
#define MIN_W 900
#define FMIN 500.0
#define FMAX 2500.0
#define PSK_BW 31.25

typedef struct { unsigned long bg, panel, panel2, grid, text, muted, green, acc, teal, yellow, red, black, amber, accd, hi, shade; } Palette;
static Display *dpy;
static Window win;
static GC gc;
static int scr, width=W0, height=H0;
static Palette c;
static double tuned=1200.0, center=1500.0, span=2000.0;   /* view: 500..2500 Hz */
static int audio_menu=0, drag_tune=0;
static int band_menu=0;               /* the Band dropdown is open */
static char audio_status[128]="Audio input not connected";
static char decode_text[256]="Waiting for signal...";
static pthread_mutex_t decode_text_mutex=PTHREAD_MUTEX_INITIALIZER;
static unsigned char *waterfall=NULL;
static Pixmap wf_pixmap=0;
static int wf_width=0, wf_height=0, wf_rows=0;
static unsigned long wf_palette[256];
static snd_pcm_t *audio_pcm=NULL;
static pthread_t audio_thread;
static atomic_int audio_running=0;
static atomic_int audio_ready=0;
static atomic_int audio_level_milli=0;
static pthread_mutex_t audio_mutex=PTHREAD_MUTEX_INITIALIZER;
/* Protect the ALSA handle against simultaneous reads and device changes. */
static pthread_mutex_t pcm_mutex=PTHREAD_MUTEX_INITIALIZER;
/* Short ring only for the spectrum/waterfall FFT. The decoder is streaming and
   needs no audio history. Sample rate is fixed at 8000 Hz. */
#define AUDIO_RATE 8000
#define AUDIO_RING 4096              /* power of two */
static float audio_ring[AUDIO_RING];
static unsigned long audio_wr=0;     /* total samples written; guarded by audio_mutex */
#define FFT_N 2048
static double spectrum_db[FFT_N/2+1];
static int spectrum_valid=0;
static char audio_devices[32][128];             /* device names to open */
static char audio_labels[32][128];              /* what the menu shows for them */
static int audio_device_count=0;
static int audio_device_selected=0;
/* TX output, chosen separately from the input. cfg_audio_out "" = the same sound card as the input (as before). */
static char audio_out_devices[32][128], audio_out_labels[32][128];
static int audio_out_count=0;
static char cfg_audio_out[128]="";

/* operating mode: 0 BPSK31, 1 PskDX (15.6 Bd), 2 PskDX-deep (7.8 Bd) */
static atomic_int rx_mode=0;
/* ---- PSK Reporter ---- */
static pskrep *pskr=NULL;
static int pskr_on=0, pskr_test=0, pk_dlg=0, pk_focus=0, pk_range=1;
static int lvl_dlg=0;   /* the TX level dialog is open */
static char my_loc[8]="", my_ant[64]="", pk_contact[64]="", pk_dial[16]="";
static void pskr_apply(void);
static atomic_int auto_scan=0;       /* automatic BPSK31 signal search in 500-3000 Hz (opens/closes channels by itself) */
static pskdx_enc *dx_enc=NULL;
static char dx_hold[400]; static int dx_hold_n=0;      /* typed text waits here until Enter / macro end / TX key */
static const char *mode_name(int m) { return m==1?"PskDX":m==2?"PskDX-deep":"BPSK31"; }
/* ---- RX: streaming PSK31 decoder, driven by the capture thread ---- */
static pthread_mutex_t dec_mutex=PTHREAD_MUTEX_INITIALIZER;
static atomic_int afc_req=1;                    /* UI -> decoder: AFC on/off */
static atomic_int tune_req_mhz=1200000;        /* UI -> decoder: carrier in mHz */
#define NCH 8
typedef struct {
    psk31_dec *dec;                 /* guarded by dec_mutex */
    pskdx_dec *dx; int dx_mode;     /* PskDX decoder, created by the capture thread when the mode needs it */
    atomic_int dx_snr10, dx_ok, dx_bad;   /* decoder -> UI */
    int used, reset, last_req, last_afc;   /* used: dec_mutex; the rest: capture thread */
    atomic_int req_mhz;             /* carrier while this channel is not the active one */
    atomic_int freq_mhz, open;      /* decoder -> UI: carrier incl. AFC, squelch */
    char buf[1024]; int len;        /* rolling decoded text (decode_text_mutex) */
    unsigned long total, scan_from;
    unsigned long rep_from;              /* PSK Reporter: decoded text before this offset has been looked at */
    int autoch; double born, last_sig;   /* opened by the automatic search (UI thread only) */
} Chan;
static Chan chans[NCH];
static atomic_int act_ch=0;                    /* active channel: follows 'tuned', owns TX and the log */
static int nch=0;
#define CUR (chans[atomic_load(&act_ch)])
#define rx_freq_mhz (CUR.freq_mhz)
#define rx_open (CUR.open)
static void rx_push(int ci,const char *s,int n) {
    Chan *c=&chans[ci];
    pthread_mutex_lock(&decode_text_mutex);
    for(int i=0;i<n;i++) {
        char ch=s[i];
        if(ch=='\r'||ch=='\n'||ch=='\t') ch=' ';
        if(c->len>=(int)sizeof c->buf-1) {
            memmove(c->buf,c->buf+256,(size_t)(c->len-256));
            c->len-=256;
        }
        c->buf[c->len++]=ch; c->total++;
    }
    c->buf[c->len]=0;
    pthread_mutex_unlock(&decode_text_mutex);
}
static void rx_clear_all(void) {
    pthread_mutex_lock(&decode_text_mutex);
    for(int i=0;i<NCH;i++) { chans[i].len=0; chans[i].buf[0]=0; chans[i].scan_from=chans[i].total; chans[i].rep_from=chans[i].total; }
    pthread_mutex_unlock(&decode_text_mutex);
}
static void log_channel_changed(void);
static int ch_list(int *order) { int n=0; for(int i=0;i<NCH;i++) if(chans[i].used) order[n++]=i; return n; }
/* a new channel at f Hz; returns its slot or -1 */
static int ch_add(double f) {
    int i=-1; for(int k=0;k<NCH;k++) if(!chans[k].used) { i=k; break; }
    if(i<0) return -1;
    psk31_dec *d=psk31_dec_new(AUDIO_RATE,f); if(!d) return -1;
    pthread_mutex_lock(&dec_mutex);
    Chan *c=&chans[i]; c->dec=d; c->used=1; c->reset=0; c->last_req=-1; c->last_afc=-1;
    atomic_store(&c->req_mhz,(int)lrint(f*1000.0)); atomic_store(&c->freq_mhz,(int)lrint(f*1000.0)); atomic_store(&c->open,0);
    pthread_mutex_unlock(&dec_mutex);
    pthread_mutex_lock(&decode_text_mutex); c->len=0; c->buf[0]=0; c->total=c->scan_from=0; c->rep_from=0; pthread_mutex_unlock(&decode_text_mutex);
    nch++;
    return i;
}
static void ch_select(int i) {
    int a=atomic_load(&act_ch);
    if(i==a||i<0||i>=NCH||!chans[i].used) return;
    chans[i].autoch=0;                               /* the operator has taken this channel over: never close it automatically */
    int f=atomic_load(&chans[i].open)?atomic_load(&chans[i].freq_mhz):atomic_load(&chans[i].req_mhz);
    if(f<300000) f=300000;
    if(f>3000000) f=3000000;
    pthread_mutex_lock(&dec_mutex);                  /* the capture thread must see tuning and active channel together */
    atomic_store(&chans[a].req_mhz,atomic_load(&tune_req_mhz));
    atomic_store(&chans[i].req_mhz,f);
    atomic_store(&tune_req_mhz,f);
    tuned=(double)f/1000.0;
    atomic_store(&act_ch,i);
    pthread_mutex_unlock(&dec_mutex);
    log_channel_changed();
}
static void ch_remove(int i) {
    if(nch<=1||i<0||i>=NCH||!chans[i].used) return;
    if(i==atomic_load(&act_ch)) { for(int k=0;k<NCH;k++) if(k!=i&&chans[k].used) { ch_select(k); break; } }
    pthread_mutex_lock(&dec_mutex);
    psk31_dec_free(chans[i].dec); chans[i].dec=NULL; chans[i].used=0; chans[i].autoch=0;
    if(chans[i].dx) { pskdx_dec_free(chans[i].dx); chans[i].dx=NULL; }
    pthread_mutex_unlock(&dec_mutex);
    nch--;
}
/* channel (other than skip) whose carrier is within tol Hz of f, else -1 */
static int ch_near(double f,double tol,int skip) {
    int best=-1; double bd=tol;
    for(int i=0;i<NCH;i++) {
        if(!chans[i].used||i==skip) continue;
        double cf=(double)(atomic_load(&chans[i].open)?atomic_load(&chans[i].freq_mhz):atomic_load(&chans[i].req_mhz))/1000.0;
        if(fabs(cf-f)<bd) { bd=fabs(cf-f); best=i; }
    }
    return best;
}


/* ---- TX: encoder -> ALSA playback; PTT through Hamlib rigctld (TCP) ----
 * Safety: the PTT is released on normal end, Esc, error, time limit, window close,
 * SIGINT/SIGTERM/SIGHUP and X connection loss. RX decoding is muted while transmitting. */
#define TX_MAX_SEC     180      /* automatic stop of a continuous transmission */
#define TX_MAX_SEC_DX  600      /* PskDX frames are slow: 12 characters take 22 s (44 s in deep mode) */
#define TX_AMPL        0.5      /* encoder amplitude (0..1); set the power with the mixer */
#define TX_LEVEL_MIN   (-40.0)   /* TX level in dB, 0 dB = TX_AMPL; +6 dB = full scale */
#define TX_LEVEL_MAX   6.0
#define TONE_MAX_SEC   60        /* safety stop of the level tone */
#define TX_PREAMBLE    8000     /* samples (1 s) of idle carrier before the text */
#define TX_POSTAMBLE   4000     /* samples (0.5 s) of idle carrier after the text */
#define TX_AUTO_MACRO 2400      /* 0.3 s of idle after a macro, then the postamble */
#define TX_AUTO_MANUAL 24000    /* 3 s of idle after hand-typed text */
static double cfg_txlevel=0.0;   /* saved TX level, dB */
static atomic_int tx_level_cdb=0;  /* the level on the air, 1/100 dB (the level tone changes it live) */
static atomic_int tx_tone=0;       /* the next / current transmission is the level tone */
static void tx_level_set(double db) {
    if(db!=db) db=0.0;
    if(db<TX_LEVEL_MIN) db=TX_LEVEL_MIN;
    if(db>TX_LEVEL_MAX) db=TX_LEVEL_MAX;
    atomic_store(&tx_level_cdb,(int)lround(db*100.0));
}
static float tx_gain(void) { return (float)pow(10.0,atomic_load(&tx_level_cdb)/2000.0); }
static int16_t tx_sample(float v) { if(v>1.f)v=1.f; if(v<-1.f)v=-1.f; return (int16_t)lrintf(v*32767.f); }
static psk31_enc *tx_enc=NULL;
static pthread_mutex_t enc_mutex=PTHREAD_MUTEX_INITIALIZER;
static atomic_int tx_auto=1;     /* switch the transmitter off by itself when the text has been sent */
static atomic_int tx_manual=0;   /* text was typed by hand during this transmission */
static atomic_int tx_req=0;      /* UI wants to transmit */
static atomic_int tx_abort=0;    /* stop at once, discard queued text */
static atomic_int tx_state=0;    /* 0 idle, 1 starting, 2 sending, 3 ending; RX muted while != 0 */
static atomic_int tx_running=0;
static pthread_t tx_thread;
static snd_pcm_t *tx_pcm=NULL;
static pthread_mutex_t tx_msg_mutex=PTHREAD_MUTEX_INITIALIZER;
static char tx_msg[128]="";
static char rig_host[64]="127.0.0.1";
static int rig_port=4532, rig_fd=-1;
static atomic_int rig_enabled=0;   /* rigctld link is up: frequency can be read */
static atomic_int ptt_route=0;     /* set by Apply: 0 none (VOX), 1 rigctld "T 1/T 0", 2 our own serial port line */
static pthread_mutex_t rig_mutex=PTHREAD_MUTEX_INITIALIZER;
static char my_call[24]="";
static char tx_hist[1024];       /* typed characters accepted by the encoder (ring) */
static unsigned long tx_typed=0, tx_view_start=0;
static volatile sig_atomic_t quit_sig=0;
static void tx_set_msg(const char *m) {
    pthread_mutex_lock(&tx_msg_mutex);
    snprintf(tx_msg,sizeof tx_msg,"%.120s",m);
    pthread_mutex_unlock(&tx_msg_mutex);
}
#ifdef _WIN32
static void msleep_ms(int ms) { Sleep((DWORD)ms); }
#else
static void msleep_ms(int ms) { struct timespec ts={ms/1000,(long)(ms%1000)*1000000L}; nanosleep(&ts,NULL); }
#endif
#ifdef _WIN32
static double mono_now(void) { LARGE_INTEGER f,t; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t); return (double)t.QuadPart/(double)f.QuadPart; }
#else
static double mono_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (double)t.tv_sec+(double)t.tv_nsec*1e-9; }
#endif

#ifdef _WIN32
#define SOCK_CLOSE(fd) closesocket((SOCKET)(fd))
#else
#define SOCK_CLOSE(fd) close(fd)
#endif
static void rig_close_nl(void) { if(rig_fd>=0) { SOCK_CLOSE(rig_fd); rig_fd=-1; } }
static void rig_close(void) { pthread_mutex_lock(&rig_mutex); rig_close_nl(); pthread_mutex_unlock(&rig_mutex); }
#ifdef _WIN32
static int rig_connect(void) {
    wp_net_init();
    struct sockaddr_in a; memset(&a,0,sizeof a);
    a.sin_family=AF_INET; a.sin_port=htons((uint16_t)rig_port);
    a.sin_addr.s_addr=inet_addr(rig_host);
    if(a.sin_addr.s_addr==INADDR_NONE) return -1;
    SOCKET s=socket(AF_INET,SOCK_STREAM,0);
    if(s==INVALID_SOCKET) return -1;
    u_long nb=1; ioctlsocket(s,FIONBIO,&nb);
    if(connect(s,(struct sockaddr*)&a,sizeof a)==SOCKET_ERROR) {
        if(WSAGetLastError()!=WSAEWOULDBLOCK) { closesocket(s); return -1; }
        fd_set wf,ef; FD_ZERO(&wf); FD_ZERO(&ef); FD_SET(s,&wf); FD_SET(s,&ef);
        struct timeval tv; tv.tv_sec=0; tv.tv_usec=800000;
        if(select(0,NULL,&wf,&ef,&tv)<=0 || FD_ISSET(s,&ef) || !FD_ISSET(s,&wf)) { closesocket(s); return -1; }
    }
    nb=0; ioctlsocket(s,FIONBIO,&nb);
    DWORD ms=1000; setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,(const char*)&ms,sizeof ms); setsockopt(s,SOL_SOCKET,SO_SNDTIMEO,(const char*)&ms,sizeof ms);
    int on=1; setsockopt(s,IPPROTO_TCP,TCP_NODELAY,(const char*)&on,sizeof on);
    return (int)s;
}
#else
static int rig_connect(void) {
    struct sockaddr_in a; memset(&a,0,sizeof a);
    a.sin_family=AF_INET; a.sin_port=htons((uint16_t)rig_port);
    if(inet_pton(AF_INET,rig_host,&a.sin_addr)!=1) return -1;
    int fd=socket(AF_INET,SOCK_STREAM,0);
    if(fd<0) return -1;
    int fl=fcntl(fd,F_GETFL,0);
    fcntl(fd,F_SETFL,fl|O_NONBLOCK);
    if(connect(fd,(struct sockaddr*)&a,sizeof a)<0) {
        if(errno!=EINPROGRESS) { close(fd); return -1; }
        struct pollfd pf; pf.fd=fd; pf.events=POLLOUT; pf.revents=0;
        if(poll(&pf,1,800)<=0) { close(fd); return -1; }
        int err=0; socklen_t l=sizeof err;
        getsockopt(fd,SOL_SOCKET,SO_ERROR,&err,&l);
        if(err) { close(fd); return -1; }
    }
    fcntl(fd,F_SETFL,fl);
    struct timeval tv; tv.tv_sec=1; tv.tv_usec=0;
    setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof tv);
    setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof tv);
    return fd;
}
#endif
/* One request/reply on the rigctld socket; one reconnect attempt. Caller holds rig_mutex. */
static int rig_xfer(const char *cmd,char *buf,size_t bsz) {
    for(int attempt=0; attempt<2; attempt++) {
        if(rig_fd<0) rig_fd=rig_connect();
        if(rig_fd<0) continue;
        if(send(rig_fd,cmd,(int)strlen(cmd),MSG_NOSIGNAL)<0) { rig_close_nl(); continue; }
        long n=(long)recv(rig_fd,buf,(int)(bsz-1),0);
        if(n<=0) { rig_close_nl(); continue; }
        buf[n]=0;
        return (int)n;
    }
    return -1;
}
/* 0 = rigctld answered "RPRT 0", otherwise an error. */
static int rig_cmd(const char *cmd) {
    char buf[128];
    pthread_mutex_lock(&rig_mutex);
    int n=rig_xfer(cmd,buf,sizeof buf);
    pthread_mutex_unlock(&rig_mutex);
    if(n<0) return -1;
    return strstr(buf,"RPRT 0")?0:-2;
}
/* One Hamlib level ("ALC", "RFPOWER_METER", "SWR" ...): 0 = ok, -1 = no link, -2 = the radio does not report it. */
static int rig_get_level(const char *name,double *v) {
    if(!atomic_load(&rig_enabled)) return -1;
    char cmd[48], b[128];
    snprintf(cmd,sizeof cmd,"l %.40s\n",name);
    pthread_mutex_lock(&rig_mutex);
    int n=rig_xfer(cmd,b,sizeof b);
    pthread_mutex_unlock(&rig_mutex);
    if(n<=0) return -1;
    if(!strncmp(b,"RPRT",4)) return -2;
    char *e; double d=strtod(b,&e);
    if(e==b) return -2;
    *v=d;
    return 0;
}
/* ---- PTT on our own serial port (PTT = RTS/DTR with CAT off; FreeDV: "Use Serial Port PTT") ----
   The line is high (+V) while transmitting. Line 0 = RTS, 1 = DTR. */
static pthread_mutex_t ser_mutex=PTHREAD_MUTEX_INITIALIZER;
static int ser_line=0;
#ifdef _WIN32
static void *ser_h=NULL;
#else
static int ser_fd=-1;
#endif
static int ser_set_nl(int ln,int on) {               /* caller holds ser_mutex */
#ifdef _WIN32
    return ser_h?wp_com_line(ser_h,ln,on):-1;
#else
    if(ser_fd<0) return -1;
    int bit=ln?TIOCM_DTR:TIOCM_RTS;
    return ioctl(ser_fd,on?TIOCMBIS:TIOCMBIC,&bit)==0?0:-1;
#endif
}
static int ser_ptt(int on) { pthread_mutex_lock(&ser_mutex); int r=ser_set_nl(ser_line,on); pthread_mutex_unlock(&ser_mutex); return r; }
static void ser_close(void) {
    pthread_mutex_lock(&ser_mutex);
#ifdef _WIN32
    if(ser_h) { ser_set_nl(ser_line,0); wp_com_close(ser_h); ser_h=NULL; }
#else
    if(ser_fd>=0) { ser_set_nl(ser_line,0); close(ser_fd); ser_fd=-1; }
#endif
    pthread_mutex_unlock(&ser_mutex);
}
/* Opens the port for PTT only. The PTT line goes low at once (opening can raise it); "Keep on" lines are held at +V. */
static int ser_open(const char *port,int ln,int fdtr,int frts,char *err,size_t en) {
    ser_close();
    pthread_mutex_lock(&ser_mutex);
    ser_line=ln;
#ifdef _WIN32
    unsigned long ec=0;
    ser_h=wp_com_open(port,ln,fdtr,frts,&ec);
    if(!ser_h) { pthread_mutex_unlock(&ser_mutex); snprintf(err,en,"cannot open %s (Windows error %lu)",port,ec); return -1; }
#else
    ser_fd=open(port,O_RDWR|O_NOCTTY|O_NONBLOCK);
    if(ser_fd<0) { int e=errno; pthread_mutex_unlock(&ser_mutex); snprintf(err,en,"cannot open %s: %s",port,strerror(e)); return -1; }
    int r=ser_set_nl(ln,0);
    if(fdtr&&ln!=1&&r==0) r=ser_set_nl(1,1);
    if(frts&&ln!=0&&r==0) r=ser_set_nl(0,1);
    if(r!=0) { int e=errno; close(ser_fd); ser_fd=-1; pthread_mutex_unlock(&ser_mutex); snprintf(err,en,"%.95s: cannot switch RTS/DTR: %.60s",port,strerror(e)); return -1; }
#endif
    pthread_mutex_unlock(&ser_mutex);
    return 0;
}
static int rig_ptt(int on) {
    int r=atomic_load(&ptt_route);
    if(r==1) return rig_cmd(on?"T 1\n":"T 0\n");
    if(r==2) return ser_ptt(on);
    return 0;                                          /* VOX */
}

static int tx_open(void) {
    const char *dev=audio_devices[audio_device_selected][0]?audio_devices[audio_device_selected]:"default";
#ifdef _WIN32
    char outname[140];
    if(cfg_audio_out[0]) { snprintf(outname,sizeof outname,"out:%s",cfg_audio_out); dev=outname; }   /* alsa_win: exactly this output */
#else
    if(cfg_audio_out[0]) dev=cfg_audio_out;
#endif
    snd_pcm_t *p=NULL;
    int rc=snd_pcm_open(&p,dev,SND_PCM_STREAM_PLAYBACK,0);
    if(rc<0) { char m[128]; snprintf(m,sizeof m,"TX: playback open failed: %.80s",snd_strerror(rc)); tx_set_msg(m); return -1; }
    snd_pcm_hw_params_t *params;
    snd_pcm_hw_params_alloca(&params);
    snd_pcm_hw_params_any(p,params);
    rc=snd_pcm_hw_params_set_access(p,params,SND_PCM_ACCESS_RW_INTERLEAVED);
    if(rc>=0) rc=snd_pcm_hw_params_set_format(p,params,SND_PCM_FORMAT_S16_LE);
    unsigned rate=AUDIO_RATE;
    if(rc>=0) rc=snd_pcm_hw_params_set_rate_near(p,params,&rate,0);
    if(rc>=0 && rate!=AUDIO_RATE) { tx_set_msg("TX: playback rate is not 8000 Hz (use a plughw: device)"); snd_pcm_close(p); return -1; }
    if(rc>=0) rc=snd_pcm_hw_params_set_channels(p,params,1);
    snd_pcm_uframes_t period=512, buffer=2048;
    if(rc>=0) rc=snd_pcm_hw_params_set_period_size_near(p,params,&period,0);
    if(rc>=0) rc=snd_pcm_hw_params_set_buffer_size_near(p,params,&buffer);
    if(rc>=0) rc=snd_pcm_hw_params(p,params);
    if(rc>=0) rc=snd_pcm_prepare(p);
    if(rc<0) { char m[128]; snprintf(m,sizeof m,"TX: playback setup failed: %.80s",snd_strerror(rc)); tx_set_msg(m); snd_pcm_close(p); return -1; }
    tx_pcm=p;
    return 0;
}
static int tx_write(const int16_t *b,int n) {
    int off=0;
    while(off<n) {
        snd_pcm_sframes_t w=snd_pcm_writei(tx_pcm,b+off,(snd_pcm_uframes_t)(n-off));
        if(w<0) { if(snd_pcm_recover(tx_pcm,(int)w,1)<0) return -1; continue; }
        off+=(int)w;
    }
    return 0;
}
/* Generates one block under enc_mutex and plays it. Returns busy flag, or -1 on audio error. */
static int tx_block(int clear) {
    float f[256]; int16_t b[256];
    double fr=(double)atomic_load(&tune_req_mhz)/1000.0;
    if(fr<300.0) fr=300.0;
    if(fr>3000.0) fr=3000.0;
    pthread_mutex_lock(&enc_mutex);
    int busy;
    if(atomic_load(&rx_mode)&&dx_enc) {
        if(clear) { int m=atomic_load(&rx_mode); pskdx_enc_free(dx_enc); dx_enc=pskdx_enc_new(m-1,fr,TX_AMPL); }   /* abort: drop everything */
        pskdx_enc_set_freq(dx_enc,fr);
        pskdx_enc_process(dx_enc,f,256);
        if(!atomic_load(&tx_req) && dx_hold_n>0) { dx_hold[dx_hold_n]=0; pskdx_enc_put(dx_enc,dx_hold); dx_hold_n=0; }   /* TX key pressed: send what is typed */
        busy=pskdx_enc_busy(dx_enc)||dx_hold_n>0;
    } else {
        if(clear) psk31_enc_clear(tx_enc);
        psk31_enc_set_freq(tx_enc,fr);
        psk31_enc_process(tx_enc,f,256);
        busy=psk31_enc_busy(tx_enc);
    }
    pthread_mutex_unlock(&enc_mutex);
    float g=tx_gain();
    for(int i=0;i<256;i++) b[i]=tx_sample(f[i]*g);
    return tx_write(b,256)<0?-1:busy;
}
/* A steady tone at the peak amplitude of the PSK signal, for setting the level. 5 ms ramps at both ends, level
   changes are spread over a block, and it never runs more than 0.5 s ahead of the clock. Returns 1 on audio error. */
static int tx_tone_run(double f0) {
    int16_t b[256]; double ph=0.0, dph=2.0*M_PI*f0/AUDIO_RATE, t0=mono_now();
    const int ramp=AUDIO_RATE/200; int r=0, stop=0; long sent=0; float g=tx_gain();
    do {
        if(!stop&&(atomic_load(&tx_abort)||!atomic_load(&tx_req))) { stop=1; tx_set_msg(""); }
        else if(!stop&&mono_now()-t0>TONE_MAX_SEC) { stop=1; tx_set_msg("TX: level tone ended (time limit)"); }
        float to=stop?g:tx_gain(), dg=(to-g)/256.f;   /* no level change in the closing ramp */
        for(int i=0;i<256;i++) {
            if(stop) { if(r>0) r--; } else if(r<ramp) r++;
            g+=dg; b[i]=tx_sample((float)(TX_AMPL*sin(ph))*g*(float)r/(float)ramp);
            ph+=dph; if(ph>2.0*M_PI) ph-=2.0*M_PI;
        }
        g=to;
        if(tx_write(b,256)<0) { tx_set_msg("TX: audio error"); return 1; }
        sent+=256;
        while((double)sent-(mono_now()-t0)*AUDIO_RATE>AUDIO_RATE/2) msleep_ms(10);
    } while(!stop||r>0);
    return 0;
}
static void tx_session(void) {
    int tone=atomic_load(&tx_tone);
    atomic_store(&tx_abort,0);
    double f0=(double)atomic_load(&tune_req_mhz)/1000.0;
    if(f0<300.0||f0>3000.0) { tx_set_msg("TX: tune the carrier to 300-3000 Hz first"); atomic_store(&tx_req,0); atomic_store(&tx_tone,0); return; }
    atomic_store(&tx_state,1);
    tx_set_msg("TX: opening audio...");
    if(tx_open()<0) { atomic_store(&tx_req,0); atomic_store(&tx_tone,0); atomic_store(&tx_state,0); return; }
    tx_set_msg("TX: PTT on");
    if(rig_ptt(1)!=0) {
        tx_set_msg(atomic_load(&ptt_route)==2?"TX: PTT FAILED - serial port error (Radio: Apply)":"TX: PTT FAILED - is rigctld running?");
        rig_ptt(0);
        snd_pcm_drop(tx_pcm); snd_pcm_close(tx_pcm); tx_pcm=NULL;
        atomic_store(&tx_req,0); atomic_store(&tx_tone,0); atomic_store(&tx_state,0);
        return;
    }
    msleep_ms(150);                              /* let the relay / PA settle before the audio */
    int err=0;
    if(tone) { atomic_store(&tx_state,2); tx_set_msg("TX: level tone"); err=tx_tone_run(f0); }
    else {
    pthread_mutex_lock(&enc_mutex);
    if(atomic_load(&rx_mode)) { if(dx_hold_n>0) { dx_hold[dx_hold_n]=0; pskdx_enc_put(dx_enc,dx_hold); dx_hold_n=0; } }
    else { psk31_enc_set_freq(tx_enc,f0); psk31_enc_hold(tx_enc,1); psk31_enc_set_tx(tx_enc,1); }
    pthread_mutex_unlock(&enc_mutex);
    atomic_store(&tx_state,2);
    atomic_store(&tx_manual,0);
    tx_set_msg("TX: transmitting");
    double t0=mono_now();
    long played=0; int quiet=0, started=0; long idle=0;
    for(;;) {
        int abort=atomic_load(&tx_abort), want=atomic_load(&tx_req);
        if(mono_now()-t0>(atomic_load(&rx_mode)?TX_MAX_SEC_DX:TX_MAX_SEC)) { tx_set_msg("TX: time limit reached"); break; }
        if(played>=TX_PREAMBLE&&!atomic_load(&rx_mode)) { pthread_mutex_lock(&enc_mutex); psk31_enc_hold(tx_enc,0); pthread_mutex_unlock(&enc_mutex); }
        int busy=tx_block(abort);
        if(busy<0) { tx_set_msg("TX: audio error"); err=1; break; }
        played+=256; if(busy) started=1;
        if(abort) { tx_set_msg("TX: aborted"); break; }
        if(want && atomic_load(&tx_auto) && !busy && played>=TX_PREAMBLE) {   /* everything sent: switch off by ourselves */
            idle+=256;
            if(idle>=(atomic_load(&tx_manual)?TX_AUTO_MANUAL:(atomic_load(&rx_mode)&&!started)?120000:TX_AUTO_MACRO)) { atomic_store(&tx_req,0); want=0; }
        } else idle=0;
        if(!want) {                              /* graceful stop: finish queued text, then postamble */
            if(!busy && played>=TX_PREAMBLE) { quiet+=256; if(quiet>=TX_POSTAMBLE) { tx_set_msg(""); break; } }
            else quiet=0;
        }
    }
    }
    atomic_store(&tx_req,0);
    atomic_store(&tx_state,3);
    if(!tone) {
    pthread_mutex_lock(&enc_mutex);
    if(atomic_load(&rx_mode)) { if(dx_enc) pskdx_enc_clear(dx_enc); dx_hold_n=0; }
    else { psk31_enc_clear(tx_enc); psk31_enc_hold(tx_enc,0); psk31_enc_set_tx(tx_enc,0); }
    pthread_mutex_unlock(&enc_mutex);
    if(!err) { for(int i=0;i<3;i++) if(tx_block(0)<0) { err=1; break; } }   /* amplitude ramp-down */
    }
    if(err) snd_pcm_drop(tx_pcm); else snd_pcm_drain(tx_pcm);
    snd_pcm_close(tx_pcm); tx_pcm=NULL;
    int ok=0;
    for(int k=0;k<6&&!ok;k++) { if(rig_ptt(0)==0) ok=1; else msleep_ms(200); }
    if(!ok) tx_set_msg("TX: PTT OFF FAILED - CHECK THE RADIO!");
    msleep_ms(300);                              /* receiver recovery before decoding again */
    atomic_store(&tx_tone,0);
    atomic_store(&tx_state,0);
}
static void *tx_worker(void *unused) {
    (void)unused;
    while(atomic_load(&tx_running)) {
        if(atomic_load(&tx_req)) tx_session(); else msleep_ms(20);
    }
    return NULL;
}
static atomic_int rig_busy=0;    /* Apply / Test PTT runs in the background */
static void tx_toggle(void) {
    if(atomic_load(&tx_req)) atomic_store(&tx_req,0);                 /* graceful: finish queued text */
    else if(atomic_load(&rig_busy)) tx_set_msg("TX: wait - the radio settings are being applied");
    else if(atomic_load(&tx_state)==0) { tx_set_msg(""); atomic_store(&tx_tone,0); atomic_store(&tx_req,1); }
}
static void tx_abort_now(void) { atomic_store(&tx_abort,1); atomic_store(&tx_req,0); }
static int tx_active(void) { return atomic_load(&tx_req)||atomic_load(&tx_state)!=0; }
/* ---------- built-in radio (CAT) management: spawns and supervises rigctld ---------- */
#define RIG_INT_PORT 14532
typedef struct { int id; char name[80]; } RigModel;
static RigModel *rig_models=NULL;
static int rig_nmodels=0, rig_models_loaded=0;
static int *rig_vis=NULL, rig_nvis=0, rig_scroll=0;
static char rig_filter[48]="";
/* cfg_cat: CAT through Hamlib rigctld (frequency) on/off. cfg_ptt: what keys the radio, 0 VOX, 1 CAT, 2 RTS, 3 DTR.
   cfg_baud 0 = Default: no -s, Hamlib uses the rig's own maximum. cfg_force_dtr/rts: hold the line at +V
   (e.g. a CAT interface powered from DTR). */
static int cfg_model=0, cfg_baud=0, cfg_cat=0, cfg_ptt=0, cfg_force_dtr=0, cfg_force_rts=0;
static const char *const ptt_names[4]={"VOX","CAT","RTS","DTR"};
#ifdef _WIN32
static char cfg_port[96]="COM3";
#else
static char cfg_port[96]="/dev/ttyUSB0";
#endif
static char cfg_model_name[80]="";
static char rig_status[160]="Rig: none (no PTT control / VOX)";
#ifdef _WIN32
#define NO_PORTS_MSG "No serial ports found - type the port, e.g. COM3"
static char tx_dev[64]="";   /* config key txdevice: part of the Windows sound output name used for transmitting (default: the output that belongs to the selected input) */
#else
#define NO_PORTS_MSG "No serial ports found (/dev/ttyUSB*, /dev/ttyACM*)"
#endif
static char rig_ports[16][96]; static int rig_nports=0;
#ifndef _WIN32
static pid_t rigd_pid=-1;
#endif
static int rig_dlg=0, rig_focus=1, cli_rig=0;
static const int rig_bauds[]={0,4800,9600,19200,38400,57600,115200};
#define NBAUDS 7
#define NMAC 8
static char mac_label[NMAC][16], mac_text[NMAC][220], mac_name[24]="", mac_qth[32]="", his_call[24]="";
static int mac_dlg=0, mac_sel=0, mac_focus=1;
typedef struct { char call[24],date[9],time_on[7],band[8],mode[12],name[32],qth[40],rst_s[8],rst_r[8]; double freq; char *raw; } Qso;
static Qso *qsos=NULL; static int nqso=0, qcap=0;
static char log_path[300]="";
static char lg_name[32]="", lg_qth[40]="", lg_rs[8]="599", lg_rr[8]="599", lg_freq[16]="";
static int cfg_uiscale=0;                               /* interface size: 100 or 150 %, 0 = choose by screen size */
static int wf_pal_idx=0;                                /* waterfall colour map */
static int lk_dlg=0, lk_focus=0;                      /* callsign lookup (HamQTH) settings window */
static char hq_user[32]="", hq_pass[80]=""; static int hq_auto=1;
static atomic_int hq_busy=0, hq_done=0;
static int log_focus=-1, log_auto[6], log_dlg=0, log_sel=0, log_scroll=0, log_confirm=0, log_dupe_hard=0;
static time_t qso_start=0;
static char log_msg[96]="", log_dupe[96]=""; static time_t log_msg_until=0; static int log_msg_ok=1;
static void mac_defaults(void);

#ifdef _WIN32
static void rig_cfg_path(char *out,size_t n,int mk) {
    char d[300]; wp_config_dir(d,sizeof d,mk);
    snprintf(out,n,"%s\\config",d);
}
#else
static void rig_cfg_path(char *out,size_t n,int mk) {
    const char *h=getenv("HOME"); if(!h||!*h) h="/tmp";
    char d[300];
    snprintf(d,sizeof d,"%s/.config",h); if(mk) mkdir(d,0700);
    snprintf(d,sizeof d,"%s/.config/digipan",h); if(mk) mkdir(d,0700);
    snprintf(out,n,"%s/.config/digipan/config",h);
}
#endif
static void set_rx_mode(int m) {
    if(m<0||m>2||tx_active()) return;
    pthread_mutex_lock(&enc_mutex);
    if(dx_enc) { pskdx_enc_free(dx_enc); dx_enc=NULL; }
    dx_hold_n=0;
    if(m) dx_enc=pskdx_enc_new(m-1,tuned,TX_AMPL);
    atomic_store(&rx_mode,m);
    pthread_mutex_unlock(&enc_mutex);
    pthread_mutex_lock(&dec_mutex);
    for(int i=0;i<NCH;i++) chans[i].reset=1;
    pthread_mutex_unlock(&dec_mutex);
}
static void rig_cfg_save(void) {
    char p[400]; rig_cfg_path(p,sizeof p,1);
    FILE *f=fopen(p,"w"); if(!f) return;
    fprintf(f,"call=%s\nmodel=%d\nname=%s\nport=%s\nbaud=%d\ncat=%d\nmyname=%s\nmyqth=%s\nautotx=%d\nmode=%d\nautoscan=%d\npskr=%d\npskrtest=%d\nlocator=%s\nantenna=%s\npskrcontact=%s\npskrdial=%s\nhqauto=%d\nhqu=%s\nhqp=%s\npalette=%d\nptt=%d\nforce_dtr=%d\nforce_rts=%d\naudio_out=%s\ntxlevel=%.1f\n",my_call,cfg_model,cfg_model_name,cfg_port,cfg_baud,cfg_cat,mac_name,mac_qth,atomic_load(&tx_auto),atomic_load(&rx_mode),atomic_load(&auto_scan),pskr_on,pskr_test,my_loc,my_ant,pk_contact,pk_dial,hq_auto,hq_user,hq_pass,wf_pal_idx,cfg_ptt,cfg_force_dtr,cfg_force_rts,cfg_audio_out,cfg_txlevel);
    if(cfg_uiscale) fprintf(f,"uiscale=%d\n",cfg_uiscale);
#ifdef _WIN32
    if(tx_dev[0]) fprintf(f,"txdevice=%s\n",tx_dev);
#endif
    for(int i=0;i<NMAC;i++) fprintf(f,"maclabel%d=%s\nmactext%d=%s\n",i+1,mac_label[i],i+1,mac_text[i]);
    fclose(f);
#ifndef _WIN32
    chmod(p,0600);                                   /* the file may hold the HamQTH password */
#endif
    pskr_apply();
}
static void rig_cfg_load(void) {
    mac_defaults();
    char p[400]; rig_cfg_path(p,sizeof p,0);
    FILE *f=fopen(p,"r"); if(!f) return;
    char l[256]; int ptt_seen=0;
    while(fgets(l,sizeof l,f)) {
        char *nl=strpbrk(l,"\r\n"); if(nl) *nl=0;
        char *eq=strchr(l,'='); if(!eq) continue;
        *eq=0; const char *k=l, *v=eq+1;
        if(!strcmp(k,"call")) snprintf(my_call,sizeof my_call,"%.20s",v);
        else if(!strcmp(k,"model")) cfg_model=atoi(v);
        else if(!strcmp(k,"name")) snprintf(cfg_model_name,sizeof cfg_model_name,"%.60s",v);
        else if(!strcmp(k,"port")) snprintf(cfg_port,sizeof cfg_port,"%.90s",v);
        else if(!strcmp(k,"baud")) { cfg_baud=atoi(v); if(cfg_baud!=0&&(cfg_baud<300||cfg_baud>4000000)) cfg_baud=9600; }
        else if(!strcmp(k,"cat")) cfg_cat=atoi(v)?1:0;
        else if(!strcmp(k,"ptt")) { int t=atoi(v); cfg_ptt=(t>=0&&t<=3)?t:0; ptt_seen=1; }
        else if(!strcmp(k,"force_dtr")) cfg_force_dtr=atoi(v)?1:0;
        else if(!strcmp(k,"force_rts")) cfg_force_rts=atoi(v)?1:0;
        else if(!strcmp(k,"audio_out")) snprintf(cfg_audio_out,sizeof cfg_audio_out,"%.120s",v);
        else if(!strcmp(k,"txlevel")) { tx_level_set(atof(v)); cfg_txlevel=atomic_load(&tx_level_cdb)/100.0; }
        else if(!strcmp(k,"autotx")) atomic_store(&tx_auto,atoi(v)?1:0);
        else if(!strcmp(k,"autoscan")) atomic_store(&auto_scan,atoi(v)?1:0);
        else if(!strcmp(k,"pskr")) pskr_on=atoi(v)?1:0;
        else if(!strcmp(k,"pskrtest")) pskr_test=atoi(v)?1:0;
        else if(!strcmp(k,"locator")) snprintf(my_loc,sizeof my_loc,"%.6s",v);
        else if(!strcmp(k,"antenna")) snprintf(my_ant,sizeof my_ant,"%.60s",v);
        else if(!strcmp(k,"pskrcontact")) snprintf(pk_contact,sizeof pk_contact,"%.60s",v);
        else if(!strcmp(k,"pskrdial")) snprintf(pk_dial,sizeof pk_dial,"%.12s",v);
        else if(!strcmp(k,"uiscale")) cfg_uiscale=atoi(v)==150?150:100;
        else if(!strcmp(k,"hqauto")) hq_auto=atoi(v)?1:0;
        else if(!strcmp(k,"palette")) { int pi=atoi(v); wf_pal_idx=(pi>=0&&pi<3)?pi:0; }
        else if(!strcmp(k,"hqu")) snprintf(hq_user,sizeof hq_user,"%.30s",v);
        else if(!strcmp(k,"hqp")) snprintf(hq_pass,sizeof hq_pass,"%.78s",v);
#ifdef _WIN32
        else if(!strcmp(k,"txdevice")) { snprintf(tx_dev,sizeof tx_dev,"%.60s",v); _putenv_s("DIGIPAN_TX_DEVICE",tx_dev); }
#endif
        else if(!strcmp(k,"mode")) { int m=atoi(v); atomic_store(&rx_mode,(m>=0&&m<=2)?m:0); }
        else if(!strcmp(k,"myname")) snprintf(mac_name,sizeof mac_name,"%.20s",v);
        else if(!strcmp(k,"myqth")) snprintf(mac_qth,sizeof mac_qth,"%.28s",v);
        else if(!strncmp(k,"maclabel",8)&&atoi(k+8)>=1&&atoi(k+8)<=NMAC) snprintf(mac_label[atoi(k+8)-1],sizeof mac_label[0],"%.12s",v);
        else if(!strncmp(k,"mactext",7)&&atoi(k+7)>=1&&atoi(k+7)<=NMAC) snprintf(mac_text[atoi(k+7)-1],sizeof mac_text[0],"%.210s",v);
    }
    fclose(f);
    if(!ptt_seen) cfg_ptt=cfg_cat?1:0;               /* config of 0.5 and older: cat=1 meant PTT through CAT */
}
static void trim_copy(char *dst,size_t n,const char *s,size_t len) {
    while(len>0&&(*s==' ')) { s++; len--; }
    while(len>0&&(s[len-1]==' '||s[len-1]=='\r'||s[len-1]=='\n')) len--;
    if(len>=n) len=n-1;
    memcpy(dst,s,len); dst[len]=0;
}
/* Parse the output of "rigctl -l": fixed columns id(6) 2sp mfg(23) model(24) ... */
static void rig_load_models(void) {
    if(rig_models_loaded) return;
    rig_models_loaded=1;
#ifdef _WIN32
    char exe[300]; char cmd[400];
    { const char *ov=getenv("DIGIPAN_RIGCTL"); if(ov&&*ov) snprintf(exe,sizeof exe,"%s",ov); else if(!wp_find_exe("rigctl",exe,sizeof exe)) return; }
    snprintf(cmd,sizeof cmd,"\"%s\" -l",exe);
#else
    const char *exe=getenv("DIGIPAN_RIGCTL"); if(!exe) exe="rigctl";
    char cmd[300]; snprintf(cmd,sizeof cmd,"%s -l 2>/dev/null",exe);
#endif
    FILE *p=popen(cmd,"r"); if(!p) return;
    int cap=0; char l[512];
    while(fgets(l,sizeof l,p)) {
        int id=atoi(l); size_t L=strlen(l);
        if(id<=0||L<32||l[6]!=' ') continue;
        char mfg[32], mod[40];
        trim_copy(mfg,sizeof mfg,l+8,23);
        trim_copy(mod,sizeof mod,l+31,L-31>24?24:L-31);
        if(rig_nmodels==cap) { cap=cap?cap*2:512; RigModel *nm=realloc(rig_models,(size_t)cap*sizeof *nm); if(!nm) break; rig_models=nm; }
        rig_models[rig_nmodels].id=id;
        snprintf(rig_models[rig_nmodels].name,sizeof rig_models[0].name,"%s %s",mfg,mod);
        rig_nmodels++;
    }
    pclose(p);
}
static void rig_refilter(void) {
    free(rig_vis); rig_vis=malloc((size_t)(rig_nmodels+1)*sizeof *rig_vis); rig_nvis=0;
    if(!rig_vis) return;
    char toks[6][48]; int nt=0;
    { const char *s=rig_filter;
      while(*s&&nt<6) { while(*s==' ') s++; if(!*s) break; int n=0; while(*s&&*s!=' '&&n<47) { toks[nt][n++]=(char)tolower((unsigned char)*s); s++; } toks[nt][n]=0; nt++; } }
    for(int i=0;i<rig_nmodels;i++) {
        char hay[120]; snprintf(hay,sizeof hay,"%d %s",rig_models[i].id,rig_models[i].name);
        for(char *q=hay;*q;q++) *q=(char)tolower((unsigned char)*q);
        int ok=1; for(int t=0;t<nt&&ok;t++) if(!strstr(hay,toks[t])) ok=0;
        if(ok) rig_vis[rig_nvis++]=i;
    }
    if(rig_scroll>rig_nvis-8) rig_scroll=rig_nvis-8;
    if(rig_scroll<0) rig_scroll=0;
}
static int rig_vis_index(void) { for(int i=0;i<rig_nvis;i++) if(rig_models[rig_vis[i]].id==cfg_model) return i; return -1; }
static void rig_select_vis(int i) {
    if(i<0) i=0;
    if(i>=rig_nvis) i=rig_nvis-1;
    if(i<0) return;
    cfg_model=rig_models[rig_vis[i]].id;
    snprintf(cfg_model_name,sizeof cfg_model_name,"%s",rig_models[rig_vis[i]].name);
    if(i<rig_scroll) rig_scroll=i;
    if(i>=rig_scroll+8) rig_scroll=i-7;
}
#ifdef _WIN32
static void rig_scan_ports(void) { rig_nports=wp_list_com(rig_ports,16); }
#else
static void rig_scan_ports(void) {
    const char *pats[]={"/dev/ttyUSB*","/dev/ttyACM*","/dev/serial/by-id/*"};
    rig_nports=0;
    for(int k=0;k<3;k++) {
        glob_t g; if(glob(pats[k],0,NULL,&g)!=0) continue;
        for(size_t i=0;i<g.gl_pathc&&rig_nports<16;i++) snprintf(rig_ports[rig_nports++],sizeof rig_ports[0],"%.90s",g.gl_pathv[i]);
        globfree(&g);
    }
}

#endif
/* Settings for one Apply, copied in the UI thread: the background thread never reads the dialog's live values. */
typedef struct { int model, baud, cat, ptt, fdtr, frts; char port[96], name[80]; } RigCfg;
static RigCfg rig_cur;                 /* what was applied last (Test PTT applies first if the dialog differs) */
static atomic_int rig_gen=0;           /* bumped when rig_status changes in the background: the UI redraws */
static void rig_note(void) { atomic_fetch_add(&rig_gen,1); }
/* rigctld options: -s only for a set baud (Default: Hamlib uses the rig's maximum), -P RTS|DTR keys that line on the CAT
   port itself (FreeDV: "PTT uses"), -C holds DTR/RTS at +V (never the PTT line, Hamlib refuses that). */
static int rigd_args(const RigCfg *r,char a[][100],int max) {
    int n=0;
#define RA(...) do { if(n<max) snprintf(a[n++],100,__VA_ARGS__); } while(0)
    RA("-m"); RA("%d",r->model); RA("-r"); RA("%s",r->port);
    if(r->baud>0) { RA("-s"); RA("%d",r->baud); }
    if(r->ptt==2) { RA("-P"); RA("RTS"); } else if(r->ptt==3) { RA("-P"); RA("DTR"); }
    { int d=r->fdtr&&r->ptt!=3, t=r->frts&&r->ptt!=2;
      if(d||t) { RA("-C"); RA("%s%s%s",d?"dtr_state=ON":"",d&&t?",":"",t?"rts_state=ON":""); } }
    RA("-t"); RA("%d",RIG_INT_PORT); RA("-T"); RA("127.0.0.1");
#undef RA
    return n;
}
#ifdef _WIN32
static void *rigd_proc=NULL;
static void *rigd_drain(void *fp) { char b[256]; while(fgets(b,sizeof b,(FILE*)fp)) {} fclose((FILE*)fp); return NULL; }   /* keep the child's stderr pipe empty */
static void rigd_stop(void) { rig_close(); if(rigd_proc) { wp_kill(rigd_proc); rigd_proc=NULL; } }
/* Start rigctld.exe (Hamlib for Windows) as a hidden child and wait until it listens. 0 = ok, else message in rig_status. */
static int rigd_start(const RigCfg *r) {
    char exe[300]; const char *ov=getenv("DIGIPAN_RIGCTLD");
    if(ov&&*ov) snprintf(exe,sizeof exe,"%s",ov);
    else if(!wp_find_exe("rigctld",exe,sizeof exe)) { snprintf(rig_status,sizeof rig_status,"Rig: rigctld.exe not found - copy Hamlib's bin folder next to digipan.exe (see WINDOWS.md)"); return -1; }
    char av[24][100]; int na=rigd_args(r,av,24);
    char cmd[1200]; int o=snprintf(cmd,sizeof cmd,"\"%s\"",exe);
    for(int i=0;i<na&&o>0&&o<(int)sizeof cmd;i++) o+=snprintf(cmd+o,sizeof cmd-(size_t)o,strchr(av[i],' ')?" \"%s\"":" %s",av[i]);
    FILE *ef=NULL; unsigned long ec=0;
    void *proc=wp_spawn(cmd,&ef,&ec);
    if(!proc) { snprintf(rig_status,sizeof rig_status,"Rig: cannot start rigctld.exe (Windows error %lu)",ec); return -1; }
    rigd_proc=proc;
    int fd=-1;
    for(int i=0;i<60;i++) {
        long code=0;
        if(!wp_alive(proc,&code)) {
            char e[200]=""; if(ef) { if(!fgets(e,sizeof e,ef)) e[0]=0; fclose(ef); ef=NULL; }
            for(char *q=e;*q;q++) if(*q=='\n'||*q=='\r') { *q=0; break; }
            snprintf(rig_status,sizeof rig_status,"Rig: rigctld failed: %.110s",e[0]?e:"check COM port/model/baud");
            CloseHandle((HANDLE)proc); rigd_proc=NULL; return -1;
        }
        fd=rig_connect();
        if(fd>=0) break;
        msleep_ms(100);
    }
    if(ef) { pthread_t t; if(pthread_create(&t,NULL,rigd_drain,ef)==0) pthread_detach(t); else fclose(ef); }
    if(fd<0) { rigd_stop(); snprintf(rig_status,sizeof rig_status,"Rig: rigctld did not start listening"); return -1; }
    pthread_mutex_lock(&rig_mutex); rig_close_nl(); rig_fd=fd; pthread_mutex_unlock(&rig_mutex);
    return 0;
}
#else
static void rigd_stop(void) {
    rig_close();
    if(rigd_pid>0) {
        kill(rigd_pid,SIGTERM);
        int done=0;
        for(int i=0;i<30&&!done;i++) { if(waitpid(rigd_pid,NULL,WNOHANG)==rigd_pid) done=1; else msleep_ms(50); }
        if(!done) { kill(rigd_pid,SIGKILL); waitpid(rigd_pid,NULL,0); }
        rigd_pid=-1;
    }
}
/* Start rigctld as a child and wait until it listens. 0 = ok, else message in rig_status. */
static int rigd_start(const RigCfg *r) {
    const char *exe=getenv("DIGIPAN_RIGCTLD"); if(!exe) exe="rigctld";
    char av[24][100]; int na=rigd_args(r,av,24);
    char *argv_[26]; argv_[0]=(char*)exe; for(int i=0;i<na;i++) argv_[i+1]=av[i]; argv_[na+1]=NULL;
    int ep[2]; if(pipe(ep)!=0) { snprintf(rig_status,sizeof rig_status,"Rig: cannot create pipe"); return -1; }
    pid_t pid=fork();
    if(pid<0) { close(ep[0]); close(ep[1]); snprintf(rig_status,sizeof rig_status,"Rig: fork failed"); return -1; }
    if(pid==0) {
        prctl(PR_SET_PDEATHSIG,SIGTERM);              /* die with us, never leave a stray rigctld */
        if(getppid()==1) _exit(1);
        int dn=open("/dev/null",O_RDWR);
        if(dn>=0) { dup2(dn,0); dup2(dn,1); }
        dup2(ep[1],2); close(ep[0]); close(ep[1]);
        execvp(exe,argv_);
        dprintf(2,"cannot run %s",exe); _exit(127);
    }
    close(ep[1]); fcntl(ep[0],F_SETFL,fcntl(ep[0],F_GETFL,0)|O_NONBLOCK);
    rigd_pid=pid;
    int fd=-1;
    for(int i=0;i<60;i++) {
        int st=0;
        if(waitpid(pid,&st,WNOHANG)==pid) {
            rigd_pid=-1;
            char e[200]="";
            ssize_t n=read(ep[0],e,sizeof e-1); if(n<0) n=0; e[n]=0;
            for(char *q=e;*q;q++) if(*q=='\n'||*q=='\r') { *q=0; break; }
            if(WIFEXITED(st)&&WEXITSTATUS(st)==127) snprintf(rig_status,sizeof rig_status,"Rig: rigctld not found - install Hamlib");
            else snprintf(rig_status,sizeof rig_status,"Rig: rigctld failed: %.110s",e[0]?e:"check port/model/baud");
            close(ep[0]); return -1;
        }
        fd=rig_connect();
        if(fd>=0) break;
        msleep_ms(100);
    }
    close(ep[0]);
    if(fd<0) { rigd_stop(); snprintf(rig_status,sizeof rig_status,"Rig: rigctld did not start listening"); return -1; }
    pthread_mutex_lock(&rig_mutex); rig_close_nl(); rig_fd=fd; pthread_mutex_unlock(&rig_mutex);
    return 0;
}
#endif
static int rig_is_numeric(const char *s) { if(!*s) return 0; for(;*s;s++) if(*s<'0'||*s>'9') return 0; return 1; }
/* (Re)start the radio link with the given settings. Runs in the background thread (rig_job). */
static void rig_apply_run(const RigCfg *r) {
    atomic_store(&ptt_route,0); atomic_store(&rig_enabled,0);
    rigd_stop(); ser_close();
    rig_cur=*r;
    if(r->ptt==1&&!r->cat) { snprintf(rig_status,sizeof rig_status,"PTT = CAT needs CAT: On (or choose VOX, RTS or DTR)"); return; }
    if(r->cat) {
        if(r->model<=0) { snprintf(rig_status,sizeof rig_status,"Select a radio model first"); return; }
        snprintf(rig_status,sizeof rig_status,"Rig: starting %.40s ...",r->name); rig_note();
        snprintf(rig_host,sizeof rig_host,"127.0.0.1"); rig_port=RIG_INT_PORT;
        if(rigd_start(r)!=0) return;
        char buf[128]; pthread_mutex_lock(&rig_mutex); int n=rig_xfer("f\n",buf,sizeof buf); pthread_mutex_unlock(&rig_mutex);
        if(n>0 && strncmp(buf,"RPRT",4)!=0) snprintf(rig_status,sizeof rig_status,"Rig: %.40s - CAT OK, %.4f MHz, PTT: %s",r->name,atof(buf)/1e6,ptt_names[r->ptt]);
        else snprintf(rig_status,sizeof rig_status,"Rig: %.40s - rigctld runs but the radio does not answer (check cable/baud/CAT menu)",r->name);
        atomic_store(&rig_enabled,1);
        if(r->ptt!=0) atomic_store(&ptt_route,1);      /* CAT, or RTS/DTR switched by Hamlib on the CAT port */
        return;
    }
    if(r->ptt>=2) {
        char e[200];
        if(ser_open(r->port,r->ptt==3,r->fdtr,r->frts,e,sizeof e)!=0) { snprintf(rig_status,sizeof rig_status,"Rig: PTT port failed: %.100s",e); return; }
        snprintf(rig_status,sizeof rig_status,"Rig: PTT on %.60s %s line, no CAT - OK",r->port,ptt_names[r->ptt]);
        atomic_store(&ptt_route,2);
        return;
    }
    snprintf(rig_status,sizeof rig_status,"Rig: PTT control off (VOX)");
}
/* Test PTT: 1 s of transmission with the applied settings, then back to receive. */
static void rig_test_run(void) {
    if(atomic_load(&ptt_route)==0) {
        if(rig_cur.ptt==0) snprintf(rig_status,sizeof rig_status,"Test PTT: PTT is VOX - nothing to switch");
        return;                                        /* otherwise Apply failed: its message stays */
    }
    snprintf(rig_status,sizeof rig_status,"Test PTT: transmitting for 1 s ..."); rig_note();
    if(rig_ptt(1)!=0) { rig_ptt(0); snprintf(rig_status,sizeof rig_status,"Test PTT failed - the radio did not switch to TX"); return; }
    msleep_ms(1000);
    int ok=0; for(int k=0;k<6&&!ok;k++) { if(rig_ptt(0)==0) ok=1; else msleep_ms(200); }
    snprintf(rig_status,sizeof rig_status,ok?"Test PTT OK: 1 s TX (%s), back to RX":"Test PTT: PTT OFF FAILED - CHECK THE RADIO! (%s)",ptt_names[rig_cur.ptt]);
}
/* Apply and Test PTT run in a background thread: a radio that does not answer must not freeze the window.
   It is one long-lived thread, not one per job: on Linux rigctld gets SIGTERM (PR_SET_PDEATHSIG) when the THREAD that
   started it ends, so that thread must live as long as the program. */
static pthread_t rig_thr; static int rig_thr_live=0, rig_job_test=0, rig_job_pending=0, rig_job_quit=0;
static pthread_mutex_t rig_job_mu=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t rig_job_cv=PTHREAD_COND_INITIALIZER;
static RigCfg rig_job_cfg;
static void *rig_worker(void *unused) {
    (void)unused;
    for(;;) {
        pthread_mutex_lock(&rig_job_mu);
        while(!rig_job_pending&&!rig_job_quit) pthread_cond_wait(&rig_job_cv,&rig_job_mu);
        if(!rig_job_pending) { pthread_mutex_unlock(&rig_job_mu); break; }
        rig_job_pending=0;
        RigCfg r=rig_job_cfg; int test=rig_job_test;
        pthread_mutex_unlock(&rig_job_mu);
        if(!test||memcmp(&r,&rig_cur,sizeof rig_cur)!=0||(atomic_load(&ptt_route)==0&&r.ptt!=0)) rig_apply_run(&r);
        if(test) { rig_note(); rig_test_run(); }
        rig_note();
        atomic_store(&rig_busy,0);
    }
    return NULL;
}
static void rig_worker_stop(void) {
    if(!rig_thr_live) return;
    pthread_mutex_lock(&rig_job_mu); rig_job_quit=1; pthread_cond_signal(&rig_job_cv); pthread_mutex_unlock(&rig_job_mu);
    pthread_join(rig_thr,NULL); rig_thr_live=0;                       /* a running Apply / Test PTT ends by itself first */
}
static void rig_snapshot(RigCfg *r) {
    memset(r,0,sizeof *r);
    r->model=cfg_model; r->baud=cfg_baud; r->cat=cfg_cat; r->ptt=cfg_ptt; r->fdtr=cfg_force_dtr; r->frts=cfg_force_rts;
    snprintf(r->port,sizeof r->port,"%s",cfg_port); snprintf(r->name,sizeof r->name,"%s",cfg_model_name);
}
/* test=0: Apply, 1: Test PTT (applies first when the settings changed). 0 = started. */
static int rig_job(int test) {
    if(atomic_load(&rig_busy)) return -1;
    if(tx_active()) { snprintf(rig_status,sizeof rig_status,"Stop the transmission first"); return -1; }
    if(!rig_thr_live) {
        if(pthread_create(&rig_thr,NULL,rig_worker,NULL)!=0) { snprintf(rig_status,sizeof rig_status,"Rig: cannot start a thread"); return -1; }
        rig_thr_live=1;
    }
    snprintf(rig_status,sizeof rig_status,test?"Test PTT ...":"Applying ...");
    atomic_store(&rig_busy,1);
    pthread_mutex_lock(&rig_job_mu);
    rig_snapshot(&rig_job_cfg); rig_job_test=test; rig_job_pending=1;
    pthread_cond_signal(&rig_job_cv);
    pthread_mutex_unlock(&rig_job_mu);
    return 0;
}
static void tx_type_char(char ch) {
    if(atomic_load(&tx_tone)) return;               /* level tone on the air or draining: not text to send */
    pthread_mutex_lock(&enc_mutex);
    char one[2]={ch,0};
    int n;
    if(atomic_load(&rx_mode)) {                       /* PskDX: collect the line, the frames start on Enter */
        n=0;
        if((unsigned char)ch<128 && dx_hold_n<(int)sizeof dx_hold-2 && dx_enc) { dx_hold[dx_hold_n++]=ch; n=1; }
        if(n==1 && (ch=='\n'||ch=='\r')) { dx_hold[dx_hold_n]=0; pskdx_enc_put(dx_enc,dx_hold); dx_hold_n=0; }
    } else n=tx_enc?psk31_enc_put(tx_enc,one):0;
    pthread_mutex_unlock(&enc_mutex);
    if(n==1) { tx_hist[tx_typed%sizeof tx_hist]=ch; tx_typed++; }
}
static void dx_flush(void) {
    pthread_mutex_lock(&enc_mutex);
    if(dx_enc&&dx_hold_n>0) { dx_hold[dx_hold_n]=0; pskdx_enc_put(dx_enc,dx_hold); dx_hold_n=0; }
    pthread_mutex_unlock(&enc_mutex);
}
static void tx_type(const char *s) { for(;*s;s++) tx_type_char(*s); if(atomic_load(&rx_mode)) dx_flush(); }
static void tx_shutdown(void) {
    atomic_store(&tx_abort,1); atomic_store(&tx_req,0);
    atomic_store(&tx_running,0);
    pthread_join(tx_thread,NULL);
    rig_worker_stop();
    rig_ptt(0); rig_close();                                          /* belt and braces */
    rigd_stop(); ser_close();
    if(tx_enc) { psk31_enc_free(tx_enc); tx_enc=NULL; }
    if(dx_enc) { pskdx_enc_free(dx_enc); dx_enc=NULL; }
}
static void on_signal(int sig) { (void)sig; quit_sig=1; }
static int on_x_io_error(Display *d) {
    (void)d;
    rig_ptt(0);                                                        /* never leave the radio keyed */
    _exit(1);
}

static unsigned long rgb(unsigned r,unsigned g,unsigned b) {
    XColor col; Colormap cm=DefaultColormap(dpy,scr);
    col.red=(unsigned short)(r*257); col.green=(unsigned short)(g*257); col.blue=(unsigned short)(b*257);
    col.flags=DoRed|DoGreen|DoBlue; XAllocColor(dpy,cm,&col); return col.pixel;
}
/* waterfall colour maps: key points {level 0..255, r, g, b}, interpolated */
static const char *const wf_pal_name[3]={"Vivid","Classic","Heat"};
static void build_palette(int idx) {
    static const int vivid[][4]={{0,2,4,24},{34,8,14,92},{70,10,50,190},{104,0,140,235},{136,0,214,214},{166,40,235,110},{196,200,240,40},{222,255,160,24},{244,255,60,40},{255,255,235,235}};
    static const int classic[][4]={{0,3,5,20},{60,20,24,96},{120,16,120,170},{175,60,215,150},{215,250,225,60},{255,255,255,235}};
    static const int heat[][4]={{0,0,0,0},{60,40,0,60},{110,150,0,60},{160,240,60,10},{205,255,170,0},{235,255,240,120},{255,255,255,255}};
    const int (*key)[4]=idx==1?classic:idx==2?heat:vivid;
    int nk=idx==1?6:idx==2?7:10;
    for (int v=0; v<256; v++) {
        int k=0; while(k<nk-2&&v>key[k+1][0]) k++;
        double t=(double)(v-key[k][0])/(double)(key[k+1][0]-key[k][0]); if(t<0)t=0; if(t>1)t=1;
        unsigned r=(unsigned)(key[k][1]+(key[k+1][1]-key[k][1])*t), g=(unsigned)(key[k][2]+(key[k+1][2]-key[k][2])*t), b=(unsigned)(key[k][3]+(key[k+1][3]-key[k][3])*t);
        wf_palette[v]=rgb(r,g,b);
    }
}
static void init_palette(void) {
    /* "front panel" theme: warm graphite, amber display accent (like a transceiver's VFO), green/red status lamps */
    c.bg=rgb(15,16,18); c.panel=rgb(23,25,28); c.panel2=rgb(34,37,42);
    c.grid=rgb(52,56,63); c.text=rgb(236,231,220); c.muted=rgb(142,136,124);
    c.green=rgb(110,224,150); c.acc=rgb(255,178,56); c.teal=rgb(64,210,196);
    c.yellow=rgb(250,214,90); c.red=rgb(255,84,72); c.black=rgb(9,10,11);
    c.amber=rgb(255,138,76); c.accd=rgb(60,43,16); c.hi=rgb(50,54,61); c.shade=rgb(19,20,23);
    build_palette(wf_pal_idx);
}
static void color(unsigned long v){ XSetForeground(dpy,gc,v); }
static unsigned long mixc_(unsigned long a,unsigned long b,double t) {     /* colour blend, packed 0xRRGGBB (TrueColor) */
    int ar=(int)((a>>16)&255),ag=(int)((a>>8)&255),ab=(int)(a&255), br=(int)((b>>16)&255),bg=(int)((b>>8)&255),bb=(int)(b&255);
    return rgb((unsigned)(ar+(br-ar)*t),(unsigned)(ag+(bg-ag)*t),(unsigned)(ab+(bb-ab)*t));
}
/* Off-screen drawing: begin_buf() redirects fill/line/txt/rect into a pixmap, end_buf() copies it to the window in one go (no flicker). */
static Drawable dst=0; static int ox=0, oy=0;
static Pixmap buf_pm=0; static int buf_w=0, buf_h=0;
static void fill(int x,int y,int w,int h,unsigned long v){ if(w<=0||h<=0)return; color(v); XFillRectangle(dpy,dst?dst:win,gc,x-ox,y-oy,(unsigned)w,(unsigned)h); }
static void line(int x1,int y1,int x2,int y2,unsigned long v){ color(v); XDrawLine(dpy,dst?dst:win,gc,x1-ox,y1-oy,x2-ox,y2-oy); }
static void txt(int x,int y,const char *s,unsigned long v){ color(v); XDrawString(dpy,dst?dst:win,gc,x-ox,y-oy,s,(int)strlen(s)); }
static void rect(int x,int y,int w,int h,unsigned long v){ color(v); XDrawRectangle(dpy,dst?dst:win,gc,x-ox,y-oy,(unsigned)w,(unsigned)h); }
/* rounded rectangle helpers (core Xlib only) */
static void rfill(int x,int y,int w,int h,int r,unsigned long v) {
    if(w<=0||h<=0) return;
    if(r*2>h) r=h/2;
    if(r*2>w) r=w/2;
    Drawable d=dst?dst:win; color(v); x-=ox; y-=oy;
    if(r<=0) { XFillRectangle(dpy,d,gc,x,y,(unsigned)w,(unsigned)h); return; }
    XFillRectangle(dpy,d,gc,x+r,y,(unsigned)(w-2*r),(unsigned)h);
    XFillRectangle(dpy,d,gc,x,y+r,(unsigned)w,(unsigned)(h-2*r));
    XFillArc(dpy,d,gc,x,y,(unsigned)(2*r),(unsigned)(2*r),90*64,90*64);
    XFillArc(dpy,d,gc,x+w-2*r-1,y,(unsigned)(2*r),(unsigned)(2*r),0,90*64);
    XFillArc(dpy,d,gc,x,y+h-2*r-1,(unsigned)(2*r),(unsigned)(2*r),180*64,90*64);
    XFillArc(dpy,d,gc,x+w-2*r-1,y+h-2*r-1,(unsigned)(2*r),(unsigned)(2*r),270*64,90*64);
}
static void rborder(int x,int y,int w,int h,int r,unsigned long v) {
    if(w<=0||h<=0) return;
    if(r*2>h) r=h/2;
    if(r*2>w) r=w/2;
    Drawable d=dst?dst:win; color(v); x-=ox; y-=oy; w-=1; h-=1;
    XDrawLine(dpy,d,gc,x+r,y,x+w-r,y); XDrawLine(dpy,d,gc,x+r,y+h,x+w-r,y+h);
    XDrawLine(dpy,d,gc,x,y+r,x,y+h-r); XDrawLine(dpy,d,gc,x+w,y+r,x+w,y+h-r);
    XDrawArc(dpy,d,gc,x,y,(unsigned)(2*r),(unsigned)(2*r),90*64,90*64);
    XDrawArc(dpy,d,gc,x+w-2*r,y,(unsigned)(2*r),(unsigned)(2*r),0,90*64);
    XDrawArc(dpy,d,gc,x,y+h-2*r,(unsigned)(2*r),(unsigned)(2*r),180*64,90*64);
    XDrawArc(dpy,d,gc,x+w-2*r,y+h-2*r,(unsigned)(2*r),(unsigned)(2*r),270*64,90*64);
}
static void panel(int x,int y,int w,int h,unsigned long fillc,unsigned long border) { rfill(x,y,w,h,8,fillc); rborder(x,y,w,h,8,border); }
/* dialog window: title strip with an amber mark on top, body below (the caller writes the title at y+26) */
static void dlg_frame(int x,int y,int w,int h) {
    rfill(x,y,w,h,8,c.panel); rfill(x,y,w,34,8,c.panel2); fill(x,y+26,w,8,c.panel2);
    line(x+1,y+34,x+w-2,y+34,c.black); rborder(x,y,w,h,8,c.grid);
    fill(x+20,y,64,3,c.acc);
}
/* selected row in a list: dim amber with a bright mark on the left */
static void sel_row(int x,int y,int w,int h) { fill(x,y,w,h,c.accd); fill(x,y,3,h,c.acc); }
/* vertical gradient between two RGB colours (cached allocation per call is cheap for small bands) */
static void vgrad(int x,int y,int w,int h,unsigned r1,unsigned g1,unsigned b1,unsigned r2,unsigned g2,unsigned b2) {
    static unsigned long cache[64]; static unsigned key[64]; static int nc=0;
    for(int i=0;i<h;i++) {
        int rr=(int)r1+((int)r2-(int)r1)*i/(h>1?h-1:1), gg=(int)g1+((int)g2-(int)g1)*i/(h>1?h-1:1), bb=(int)b1+((int)b2-(int)b1)*i/(h>1?h-1:1);
        unsigned k=((unsigned)rr<<16)|((unsigned)gg<<8)|(unsigned)bb; unsigned long px=0; int f=0;
        for(int j=0;j<nc;j++) if(key[j]==k) { px=cache[j]; f=1; break; }
        if(!f) { px=rgb((unsigned)rr,(unsigned)gg,(unsigned)bb); if(nc<64) { key[nc]=k; cache[nc]=px; nc++; } }
        fill(x,y+i,w,1,px);
    }
}
static int tw(const char *t) { XFontStruct *f=ui_fs; return f?XTextWidth(f,t,(int)strlen(t)):(int)strlen(t)*7; }
static void lamp(int cx,int cy,int r,unsigned long col,int on);
static int chip(int x,int y,const char *t,unsigned long col,int on) {   /* status pill with a lamp; returns its width */
    int w=tw(t)+30; rfill(x,y,w,22,11,c.shade); rborder(x,y,w,22,11,c.grid);
    lamp(x+11,y+11,3,col,on); txt(x+20,y+15,t,on?c.text:c.muted); return w;
}
static int bx0, by0, bw0, bh0;
static int full_buf=0;   /* draw() renders the whole window off-screen; nested buffers are then no-ops */
static void begin_buf(int x,int y,int w,int h) {
    if(w<1||h<1||full_buf) return;
    if(!buf_pm||w>buf_w||h>buf_h) {
        if(buf_pm) XFreePixmap(dpy,buf_pm);
        buf_w=w>buf_w?w:buf_w; buf_h=h>buf_h?h:buf_h;
        buf_pm=XCreatePixmap(dpy,win,(unsigned)buf_w,(unsigned)buf_h,(unsigned)DefaultDepth(dpy,scr));
    }
    dst=buf_pm; ox=x; oy=y; ui_buf=buf_pm; ui_ox=x; ui_oy=y; bx0=x; by0=y; bw0=w; bh0=h;
}
static void end_buf(void) {
    if(!dst||full_buf) return;
    XCopyArea(dpy,buf_pm,win,gc,0,0,(unsigned)bw0,(unsigned)bh0,bx0,by0);
    dst=0; ox=oy=0; ui_buf=0;
}
/* Buttons look like the keys of a radio front panel: a raised key with a dark lower edge. active = selected (amber). */
static void key_body(int x,int y,int w,int h,int active) {
    rfill(x,y+1,w,h,5,c.black);                                               /* lower edge / shadow */
    rfill(x,y,w,h-1,5,active?c.accd:c.panel2); rborder(x,y,w,h-1,5,active?c.acc:c.grid);
    line(x+5,y+1,x+w-6,y+1,active?mixc_(c.accd,c.acc,0.35):c.hi);           /* top highlight */
}
static void button(int x,int y,int w,int h,const char *s,int active) {
    key_body(x,y,w,h,active);
    int t=tw(s); int tx_=(t+16<=w)?x+(w-t)/2:x+8; txt(tx_,y+h/2+4,s,active?c.acc:c.text);
}
/* a round status lamp, r = radius */
static void lamp(int cx,int cy,int r,unsigned long col,int on) {
    if(on) rfill(cx-r-2,cy-r-2,2*r+4,2*r+4,r+2,mixc_(c.panel2,col,0.25));   /* glow */
    rfill(cx-r,cy-r,2*r+1,2*r+1,r,on?col:c.black);
    if(!on) rborder(cx-r-1,cy-r-1,2*r+3,2*r+3,r+1,c.grid);
}
/* on/off key: a lamp on the left shows the state (lit green = on) */
static void toggle_btn(int x,int y,int w,int h,const char *s,int on) {
    key_body(x,y,w,h,0);
    int t=tw(s), tx_=x+(w-t)/2+6;
    lamp(tx_-10,y+h/2-1,3,c.green,on);
    txt(tx_,y+h/2+4,s,on?c.text:c.muted);
}
/* text with extra letter spacing (labels, brand) */
static int txt_sp(int x,int y,const char *s,int sp,unsigned long v) {
    char one[2]={0,0};
    for(;*s;s++) { one[0]=*s; txt(x,y,one,v); x+=tw(one)+sp; }
    return x;
}
/* Seven-segment display: digits, '.', '-' and ' '. Unlit segments are drawn faintly, like a real LCD. Returns the width. */
static int seg7(int x,int y,int dw,int dh,const char *s,unsigned long on,unsigned long off,int draw_it) {
    static const unsigned char m[10]={0x3F,0x06,0x5B,0x4F,0x66,0x6D,0x7D,0x07,0x7F,0x6F};   /* bits: a b c d e f g */
    int t=dh/9; if(t<2) t=2;
    int x0=x, hh=(dh-t)/2;
    for(;*s;s++) {
        if(*s=='.') { if(draw_it) fill(x,y+dh-t,t,t,on); x+=t+3; continue; }
        unsigned bits=(*s>='0'&&*s<='9')?m[*s-'0']:(*s=='-'?0x40:0);
        if(draw_it) for(int k=0;k<7;k++) {
            unsigned long col=(bits>>k)&1?on:off;
            switch(k) {
            case 0: fill(x+t,y,dw-2*t,t,col); break;                  /* a top */
            case 1: fill(x+dw-t,y+t,t,hh-t,col); break;               /* b upper right */
            case 2: fill(x+dw-t,y+hh+t,t,hh-t,col); break;            /* c lower right */
            case 3: fill(x+t,y+2*hh,dw-2*t,t,col); break;             /* d bottom */
            case 4: fill(x,y+hh+t,t,hh-t,col); break;                 /* e lower left */
            case 5: fill(x,y+t,t,hh-t,col); break;                    /* f upper left */
            case 6: fill(x+t,y+hh,dw-2*t,t,col); break;               /* g middle */
            }
        }
        x+=dw+4;
    }
    return x-x0;
}
static double freq_at_x(int x,int left,int w) {
    double lo=center-span/2.0, hi=center+span/2.0;
    if (w < 1) return tuned;
    if (x < left) x = left;
    if (x > left + w) x = left + w;
    return lo+(double)(x-left)/(double)w*(hi-lo);
}
static int x_at_freq(double f,int left,int w) {
    double lo=center-span/2.0;
    return left+(int)lrint((f-lo)/span*w);
}
static void update_spectrum_cache(void) {
    double re[FFT_N], im[FFT_N];
    float local[FFT_N];
    pthread_mutex_lock(&audio_mutex);
    unsigned long wr=audio_wr;
    int have=(wr>=FFT_N);
    if(have) for(unsigned i=0;i<FFT_N;i++) local[i]=audio_ring[(wr-FFT_N+i)&(AUDIO_RING-1)];
    pthread_mutex_unlock(&audio_mutex);

    if(!have) {
        for(int k=0;k<=FFT_N/2;k++) spectrum_db[k]=-100.0;
        spectrum_valid=1;
        return;
    }
    for(int i=0;i<FFT_N;i++) {
        double win=0.5-0.5*cos(2.0*M_PI*(double)i/(double)(FFT_N-1));
        re[i]=(double)local[i]*win;
        im[i]=0.0;
    }
    /* In-place radix-2 Cooley-Tukey FFT. One FFT per refresh replaces
       thousands of per-pixel trigonometric operations. */
    unsigned j=0;
    for(unsigned i=1;i<FFT_N;i++) {
        unsigned bit=FFT_N>>1;
        for(;j&bit;bit>>=1) j^=bit;
        j^=bit;
        if(i<j) {
            double t=re[i]; re[i]=re[j]; re[j]=t;
            t=im[i]; im[i]=im[j]; im[j]=t;
        }
    }
    for(unsigned len=2;len<=FFT_N;len<<=1) {
        double angle=-2.0*M_PI/(double)len;
        double wr0=cos(angle), wi0=sin(angle);
        for(unsigned base=0;base<FFT_N;base+=len) {
            double wr=1.0, wi=0.0;
            unsigned half=len>>1;
            for(unsigned k=0;k<half;k++) {
                unsigned a=base+k, b=a+half;
                double tr=wr*re[b]-wi*im[b];
                double ti=wr*im[b]+wi*re[b];
                re[b]=re[a]-tr; im[b]=im[a]-ti;
                re[a]+=tr; im[a]+=ti;
                double nwr=wr*wr0-wi*wi0;
                wi=wr*wi0+wi*wr0; wr=nwr;
            }
        }
    }
    const double norm=(double)FFT_N*0.25; /* Hann-window coherent gain */
    for(int k=0;k<=FFT_N/2;k++) {
        double mag=hypot(re[k],im[k])/norm;
        spectrum_db[k]=20.0*log10(mag+1e-7);
    }
    spectrum_valid=1;
}
/* ---------- automatic signal search (BPSK31, 500-3000 Hz) ----------
 * The spectrum is averaged over ~2 s. A BPSK31 signal is a ~30 Hz wide hump (idle = two lines, carrier null),
 * so a +-20 Hz boxcar sum is used to find it. A candidate that stays for 3 s gets a channel; if that channel does
 * not decode anything within 25 s it is closed again and the frequency is ignored for 90 s. */
#define SC_LO_HZ 500.0
#define SC_HI_HZ 3000.0
#define SC_HB 5                      /* boxcar half width in bins (3.9 Hz each) */
#define SC_MAX_AUTO 6
#define SC_LOC 64                    /* local noise window: +-64 bins (250 Hz) */
static double sc_avg[FFT_N/2+1]; static int sc_have=0, sc_tick=0;
static struct { double f, until; } sc_black[16]; static int sc_nblack=0;
static struct { double f; int hits, seen; } sc_cand[8]; static int sc_ncand=0;
static int sc_cmp(const void *a,const void *b) { double x=*(const double*)a, y=*(const double*)b; return x<y?-1:x>y; }
static double sc_binhz(void) { return (double)AUDIO_RATE/(double)FFT_N; }
/* Noise level around bin k (60th percentile). The global floor alone is not enough: with a receiver filter narrower than
 * the searched band it comes from the empty stopband, and then the plain noise inside the passband looks like a signal. */
static double sc_local(const double *B,int k,int lo,int hi) {
    double v[2*SC_LOC+1]; int a=k-SC_LOC<lo?lo:k-SC_LOC, b=k+SC_LOC>hi?hi:k+SC_LOC, n=b-a+1;
    memcpy(v,B+a,sizeof(double)*(size_t)n); qsort(v,(size_t)n,sizeof(double),sc_cmp);
    return v[n*3/5];
}
static int sc_blacklisted(double f,double now) { for(int i=0;i<sc_nblack;i++) if(now<sc_black[i].until&&fabs(sc_black[i].f-f)<25.0) return 1; return 0; }
static void sc_blacklist(double f,double now) {
    int k=-1; for(int i=0;i<sc_nblack;i++) if(now>=sc_black[i].until) { k=i; break; }
    if(k<0) { if(sc_nblack<16) k=sc_nblack++; else k=0; }
    sc_black[k].f=f; sc_black[k].until=now+90.0;
}
static void sc_accumulate(void) {              /* call after every spectrum update (5 per second) */
    for(int k=0;k<=FFT_N/2;k++) { double p=pow(10.0,spectrum_db[k]/10.0); sc_avg[k]=sc_have?0.85*sc_avg[k]+0.15*p:p; }
    sc_have=1;
}
static void sc_run(void) {
    if(!atomic_load(&auto_scan)||atomic_load(&rx_mode)!=0||atomic_load(&tx_state)!=0||!audio_pcm||!spectrum_valid||!sc_have) { sc_ncand=0; return; }
    double now=mono_now(), bh=sc_binhz();
    int lo=(int)(SC_LO_HZ/bh), hi=(int)(SC_HI_HZ/bh), n=hi-lo+1;
    static double B[FFT_N/2+1], tmp[FFT_N/2+1];
    for(int k=lo;k<=hi;k++) { double sum=0; for(int j=k-SC_HB;j<=k+SC_HB;j++) sum+=sc_avg[j]; B[k]=sum; }
    memcpy(tmp,B+lo,sizeof(double)*(size_t)n); qsort(tmp,(size_t)n,sizeof(double),sc_cmp);
    double floor_=tmp[n/4]*1.4, thr=floor_*pow(10.0,0.9);          /* 25th percentile + 1.5 dB = noise floor; signal needs +9 dB */
    if(thr<(double)(2*SC_HB+1)*3.2e-8) thr=(double)(2*SC_HB+1)*3.2e-8;   /* absolute minimum (about -75 dB per bin): digital silence / dead input is not a signal */
    /* existing channels: keep or close the ones this search has opened */
    for(int i=0;i<NCH;i++) {
        Chan *c=&chans[i]; if(!c->used||!c->autoch) continue;
        double cf=(double)(atomic_load(&c->open)?atomic_load(&c->freq_mhz):atomic_load(&c->req_mhz))/1000.0;
        int kb=(int)lrint(cf/bh); double sig=0;
        if(kb-SC_HB>=0&&kb+SC_HB<=FFT_N/2) { for(int j=kb-SC_HB;j<=kb+SC_HB;j++) sig+=sc_avg[j]; }
        if(sig>thr*0.5||atomic_load(&c->open)) c->last_sig=now;
        if(i==atomic_load(&act_ch)) continue;                       /* never take the active channel away from the operator */
        pthread_mutex_lock(&decode_text_mutex); unsigned long tot=c->total; pthread_mutex_unlock(&decode_text_mutex);
        if(tot==0&&now-c->born>25.0) { sc_blacklist(cf,now); ch_remove(i); }
        else if(now-c->last_sig>60.0) ch_remove(i);
    }
    /* candidates: local maxima of the boxcar sum above the threshold */
    int seen_before=sc_ncand; (void)seen_before;
    for(int i=0;i<sc_ncand;i++) sc_cand[i].seen=0;
    int nauto=0; for(int i=0;i<NCH;i++) if(chans[i].used&&chans[i].autoch) nauto++;
    for(int k=lo;k<=hi;k++) {
        if(B[k]<=thr) continue;
        int ismax=1; for(int j=k-2*SC_HB;j<=k+2*SC_HB&&ismax;j++) { if(j<lo||j>hi||j==k) continue; if(B[j]>B[k]||(B[j]==B[k]&&j<k)) ismax=0; }
        if(!ismax) continue;
        if(B[k]<=sc_local(B,k,lo,hi)*pow(10.0,0.45)) continue;             /* and +4.5 dB over its own surroundings */
        double sw=0,sk=0; for(int j=k-SC_HB;j<=k+SC_HB;j++) { sw+=sc_avg[j]; sk+=sc_avg[j]*j; }
        double f=sk/sw*bh;
        if(f<SC_LO_HZ||f>SC_HI_HZ||sc_blacklisted(f,now)) continue;
        int o=ch_near(f,20.0,-1); if(o>=0) continue;                 /* already has a channel */
        int m=-1; for(int i=0;i<sc_ncand;i++) if(fabs(sc_cand[i].f-f)<12.0) { m=i; break; }
        if(m<0) { if(sc_ncand>=8) continue; m=sc_ncand++; sc_cand[m].f=f; sc_cand[m].hits=0; }
        sc_cand[m].f=f; sc_cand[m].hits++; sc_cand[m].seen=1;
        if(sc_cand[m].hits>=3&&nauto<SC_MAX_AUTO&&nch<NCH) {
            int ni=ch_add(f);
            if(ni>=0) { chans[ni].autoch=1; chans[ni].born=chans[ni].last_sig=now; nauto++; sc_cand[m].hits=-1000; }
        }
    }
    int w=0; for(int i=0;i<sc_ncand;i++) if(sc_cand[i].seen) sc_cand[w++]=sc_cand[i]; sc_ncand=w;
}
static double real_level_at_hz(double hz) {
    if(!spectrum_valid) return -100.0;
    if(hz<0) hz=0;
    double bin=hz*(double)FFT_N/8000.0;
    if(bin>=FFT_N/2) return spectrum_db[FFT_N/2];
    int lo=(int)bin;
    double frac=bin-(double)lo;
    return spectrum_db[lo]*(1.0-frac)+spectrum_db[lo+1]*frac;
}

#ifdef _WIN32
static void enumerate_audio_devices(void) {
    aw_rescan();
    audio_device_count=0; audio_out_count=0;
    snprintf(audio_devices[audio_device_count++],128,"default");
    int n=aw_input_count();
    for(int i=0;i<n&&audio_device_count<30;i++) snprintf(audio_devices[audio_device_count++],128,"%s",aw_input_name(i));
    for(int i=0;i<audio_device_count;i++) snprintf(audio_labels[i],128,"%s",audio_devices[i]);
    n=aw_output_count();
    for(int i=0;i<n&&audio_out_count<30;i++) { snprintf(audio_out_devices[audio_out_count],128,"%s",aw_output_name(i)); snprintf(audio_out_labels[audio_out_count],128,"%s",aw_output_name(i)); audio_out_count++; }
}
#else
/* Every PCM device of every card, by direction (snd_ctl_pcm_info): a playback-only device (HDMI) is not offered as input. */
static void enumerate_audio_devices(void) {
    audio_device_count=0; audio_out_count=0;
    snprintf(audio_devices[0],128,"default"); snprintf(audio_labels[0],128,"default"); audio_device_count=1;
    int card=-1;
    while(snd_card_next(&card)==0 && card>=0) {
        char hw[16]; snprintf(hw,sizeof hw,"hw:%d",card);
        snd_ctl_t *ctl=NULL; if(snd_ctl_open(&ctl,hw,0)<0) continue;
        snd_ctl_card_info_t *ci; snd_ctl_card_info_alloca(&ci);
        char cname[80]=""; if(snd_ctl_card_info(ctl,ci)>=0) snprintf(cname,sizeof cname,"%s",snd_ctl_card_info_get_name(ci));
        snd_pcm_info_t *pi; snd_pcm_info_alloca(&pi);
        int dev=-1;
        while(snd_ctl_pcm_next_device(ctl,&dev)==0 && dev>=0) {
            for(int dir=0;dir<2;dir++) {
                snd_pcm_info_set_device(pi,(unsigned)dev); snd_pcm_info_set_subdevice(pi,0);
                snd_pcm_info_set_stream(pi,dir?SND_PCM_STREAM_PLAYBACK:SND_PCM_STREAM_CAPTURE);
                if(snd_ctl_pcm_info(ctl,pi)<0) continue;
                const char *pn=snd_pcm_info_get_name(pi);
                char lab[128];
                if(pn&&*pn&&strcmp(pn,cname)) snprintf(lab,sizeof lab,"plughw:%d,%d  %.40s: %.40s",card,dev,cname,pn);
                else snprintf(lab,sizeof lab,"plughw:%d,%d  %.60s",card,dev,cname);
                if(dir==0&&audio_device_count<30) { snprintf(audio_devices[audio_device_count],128,"plughw:%d,%d",card,dev); snprintf(audio_labels[audio_device_count++],128,"%s",lab); }   /* plug: rate/channel conversion */
                if(dir==1&&audio_out_count<30) { snprintf(audio_out_devices[audio_out_count],128,"plughw:%d,%d",card,dev); snprintf(audio_out_labels[audio_out_count++],128,"%s",lab); }
            }
        }
        snd_ctl_close(ctl);
    }
}
#endif
static int audio_out_index(void) { for(int i=0;i<audio_out_count;i++) if(!strcmp(audio_out_devices[i],cfg_audio_out)) return i; return -1; }
static void *audio_capture_worker(void *unused) {
    (void)unused;
    int16_t buf[512];
    while(atomic_load(&audio_running)) {
        /* Hold the PCM handle only while waiting/reading. snd_pcm_wait() with a
           timeout keeps a stalled device from blocking the UI thread forever. */
        pthread_mutex_lock(&pcm_mutex);
        snd_pcm_t *pcm=audio_pcm;
        if(!pcm) {
            pthread_mutex_unlock(&pcm_mutex);
            struct timespec ts={0,10000000}; nanosleep(&ts,NULL);
            continue;
        }
        /* A capture stream stays idle in PREPARED state (also after an xrun recovery)
           and snd_pcm_wait() would then time out forever: start it explicitly. */
        if(snd_pcm_state(pcm)==SND_PCM_STATE_PREPARED) snd_pcm_start(pcm);
        int w=snd_pcm_wait(pcm,100);
        if(w==0) { pthread_mutex_unlock(&pcm_mutex); continue; }   /* timeout */
        snd_pcm_sframes_t got;
        if(w<0) got=w; else got=snd_pcm_readi(pcm,buf,512);
        int recover_failed=0;
        if(got<0 && snd_pcm_recover(pcm,(int)got,1)<0) recover_failed=1;
        pthread_mutex_unlock(&pcm_mutex);
        if(got<0) {
            if(recover_failed) {
                atomic_store(&audio_ready,0);
                struct timespec ts={0,50000000}; nanosleep(&ts,NULL);
            }
            continue;
        }
        if(got==0) continue;
        float tmp[512];
        double sum=0;
        for(snd_pcm_sframes_t i=0;i<got;i++) {
            tmp[i]=(float)buf[i]/32768.0f;
            sum+=(double)tmp[i]*tmp[i];
        }
        /* spectrum ring (circular, no memmove) */
        pthread_mutex_lock(&audio_mutex);
        for(snd_pcm_sframes_t i=0;i<got;i++) audio_ring[(audio_wr+(unsigned long)i)&(AUDIO_RING-1)]=tmp[i];
        audio_wr+=(unsigned long)got;
        pthread_mutex_unlock(&audio_mutex);
        /* streaming decode */
        pthread_mutex_lock(&dec_mutex);
        { int txs=atomic_load(&tx_state)!=0, act=atomic_load(&act_ch), afc=atomic_load(&afc_req);
          for(int i=0;i<NCH;i++) {
            Chan *c=&chans[i];
            if(!c->dec) continue;
            if(txs) { c->reset=1; atomic_store(&c->open,0); continue; }   /* do not decode our own signal */
            int md=atomic_load(&rx_mode);
            int req=(i==act)?atomic_load(&tune_req_mhz):atomic_load(&c->req_mhz);
            if(md!=0) {
                if(!c->dx||c->dx_mode!=md) {
                    if(c->dx) pskdx_dec_free(c->dx);
                    c->dx=pskdx_dec_new(md-1,(double)req/1000.0); c->dx_mode=md; c->last_req=req; c->reset=0;
                    atomic_store(&c->dx_ok,0); atomic_store(&c->dx_bad,0); atomic_store(&c->dx_snr10,-990);
                    if(!c->dx) continue;
                }
                if(c->reset) { pskdx_dec_reset(c->dx); c->reset=0; c->last_req=-1; }
                if(req!=c->last_req) { pskdx_dec_set_freq(c->dx,(double)req/1000.0); c->last_req=req; }
                char out[64];
                int k=pskdx_dec_process(c->dx,tmp,(int)got,out,(int)sizeof out);
                pskdx_status ds; pskdx_dec_status(c->dx,&ds);
                atomic_store(&c->freq_mhz,(int)lrint(ds.freq_hz*1000.0));
                atomic_store(&c->open,ds.locked);
                atomic_store(&c->dx_snr10,(int)lrint(ds.snr_db*10.0)); atomic_store(&c->dx_ok,ds.frames_ok); atomic_store(&c->dx_bad,ds.frames_bad);
                if(k>0) rx_push(i,out,k);
                continue;
            }
            if(c->dx) { pskdx_dec_free(c->dx); c->dx=NULL; c->last_req=-1; }
            if(c->reset) { psk31_dec_reset(c->dec); c->reset=0; c->last_req=-1; }
            if(req!=c->last_req) { psk31_dec_set_freq(c->dec,(double)req/1000.0); c->last_req=req; }
            if(afc!=c->last_afc) { psk31_dec_set_afc(c->dec,afc,20.0); c->last_afc=afc; }
            char out[64];
            int k=psk31_dec_process(c->dec,tmp,(int)got,out,(int)sizeof out);
            psk31_status st; psk31_dec_status(c->dec,&st);
            atomic_store(&c->freq_mhz,(int)lrint(st.freq_hz*1000.0));
            atomic_store(&c->open,st.squelch_open);
            if(k>0) rx_push(i,out,k);
          } }
        pthread_mutex_unlock(&dec_mutex);
        atomic_store(&audio_level_milli,(int)(sqrt(sum/(double)got)*1000.0));
        atomic_store(&audio_ready,1);
    }
    return NULL;
}
static int audio_start(const char *device) {
    int rc;
    pthread_mutex_lock(&pcm_mutex);
    if(audio_pcm) {
        snd_pcm_drop(audio_pcm);
        snd_pcm_close(audio_pcm);
        audio_pcm=NULL;
    }
    rc=snd_pcm_open(&audio_pcm,device,SND_PCM_STREAM_CAPTURE,0);
    if(rc<0) {
        snprintf(audio_status,sizeof audio_status,"Audio open failed: %.80s",snd_strerror(rc));
        pthread_mutex_unlock(&pcm_mutex);
        return -1;
    }
    snd_pcm_hw_params_t *params;
    snd_pcm_hw_params_alloca(&params);
    snd_pcm_hw_params_any(audio_pcm,params);
    rc=snd_pcm_hw_params_set_access(audio_pcm,params,SND_PCM_ACCESS_RW_INTERLEAVED);
    if(rc>=0) rc=snd_pcm_hw_params_set_format(audio_pcm,params,SND_PCM_FORMAT_S16_LE);
    unsigned rate=AUDIO_RATE;
    if(rc>=0) rc=snd_pcm_hw_params_set_rate_near(audio_pcm,params,&rate,0);
    if(rc>=0 && rate!=AUDIO_RATE) {
        /* The decoder, FFT and waterfall assume 8000 Hz. Refuse anything else. */
        snprintf(audio_status,sizeof audio_status,"Device runs at %u Hz, need %d (use a plughw: device)",rate,AUDIO_RATE);
        snd_pcm_close(audio_pcm); audio_pcm=NULL;
        pthread_mutex_unlock(&pcm_mutex);
        return -1;
    }
    if(rc>=0) rc=snd_pcm_hw_params_set_channels(audio_pcm,params,1);
    snd_pcm_uframes_t period=512, buffer=2048;
    if(rc>=0) rc=snd_pcm_hw_params_set_period_size_near(audio_pcm,params,&period,0);
    if(rc>=0) rc=snd_pcm_hw_params_set_buffer_size_near(audio_pcm,params,&buffer);
    if(rc>=0) rc=snd_pcm_hw_params(audio_pcm,params);
    if(rc<0) {
        snprintf(audio_status,sizeof audio_status,"Audio params failed: %.70s",snd_strerror(rc));
        snd_pcm_close(audio_pcm);
        audio_pcm=NULL;
        pthread_mutex_unlock(&pcm_mutex);
        return -1;
    }
    rc=snd_pcm_prepare(audio_pcm);
    if(rc<0) {
        snprintf(audio_status,sizeof audio_status,"Audio prepare failed: %.70s",snd_strerror(rc));
        snd_pcm_close(audio_pcm);
        audio_pcm=NULL;
        pthread_mutex_unlock(&pcm_mutex);
        return -1;
    }
    snprintf(audio_status,sizeof audio_status,"Audio OK: %s @ %u Hz",device,rate);
    pthread_mutex_unlock(&pcm_mutex);
    pthread_mutex_lock(&dec_mutex);
    for(int i=0;i<NCH;i++) if(chans[i].dec) { psk31_dec_reset(chans[i].dec); chans[i].last_req=-1; }   /* fresh state for the new stream */
    pthread_mutex_unlock(&dec_mutex);
    return 0;
}
static void update_waterfall_row(int w, int h) {
    if (w < 1 || h < 1) return;
    if (wf_width != w || wf_height != h || !waterfall) {
        free(waterfall);
        waterfall = calloc((size_t)w * (size_t)h, 1);
        if (wf_pixmap) { XFreePixmap(dpy,wf_pixmap); wf_pixmap=0; }
        wf_width = w;
        wf_height = h;
        wf_rows = 0;
    }
    if (!waterfall) return;

    if (h > 1)
        memmove(waterfall + w, waterfall, (size_t)w * (size_t)(h-1));

    for (int px=0; px<w; px++) {
        double f = center - span/2.0 + (double)px/(double)w*span;
        double lv = real_level_at_hz(f);
        int v = (int)((lv + 100.0) * 2.55);
        if (v < 0) v=0;
        if (v > 255) v=255;
        waterfall[px]=(unsigned char)v;
    }
    wf_rows++;
}

static int last_cursor_x = -1;
static int last_cursor_bw = -1;
static int waterfall_screen_y = 0;
static int waterfall_screen_h = 0;

/* Phase scope + tuning indicator (BPSK31, active channel): the last symbol decision points, and where the AFC sits. */
static float scope_iq[2*PSK31_SCOPE_N]; static int scope_n=0, scope_open=0; static double scope_afc=0, scope_coh=0;
static void scope_update(void) {
    scope_n=0;
    if(atomic_load(&rx_mode)!=0||atomic_load(&tx_state)!=0) return;
    pthread_mutex_lock(&dec_mutex);
    { Chan *ch=&chans[atomic_load(&act_ch)];
      if(ch->dec) { scope_n=psk31_dec_scope(ch->dec,scope_iq,PSK31_SCOPE_N); psk31_status st; psk31_dec_status(ch->dec,&st);
                    scope_open=st.squelch_open; scope_coh=st.coherence; scope_afc=st.freq_hz-(double)atomic_load(&tune_req_mhz)/1000.0; } }
    pthread_mutex_unlock(&dec_mutex);
}
static unsigned long mixc(unsigned long a,unsigned long b,double t) { return mixc_(a,b,t); }
static void draw_scope_pix(Pixmap pm,int w) {
    if(scope_n<2) return;
    const int S=84, x0=w-S-12, y0=12, cx=x0+S/2, cy=y0+S/2, R=S/2-8;
    XSetForeground(dpy,gc,c.black); XFillRectangle(dpy,pm,gc,x0,y0,(unsigned)S+1,(unsigned)S+32);
    XSetForeground(dpy,gc,scope_open?c.acc:c.grid); XDrawRectangle(dpy,pm,gc,x0,y0,(unsigned)S,(unsigned)S+32);
    XSetForeground(dpy,gc,c.grid);
    XDrawLine(dpy,pm,gc,x0+3,cy,x0+S-3,cy); XDrawLine(dpy,pm,gc,cx,y0+3,cx,y0+S-3);
    for(int k=0;k<24;k++) { double a0=2*M_PI*k/24, a1=2*M_PI*(k+1)/24; XDrawLine(dpy,pm,gc,cx+(int)lrint(R*cos(a0)),cy+(int)lrint(R*sin(a0)),cx+(int)lrint(R*cos(a1)),cy+(int)lrint(R*sin(a1))); }
    unsigned long hot=scope_open?c.green:c.muted;
    for(int k=0;k<scope_n;k++) {
        double a=(double)(k+1)/scope_n, X=scope_iq[2*k], Y=scope_iq[2*k+1];
        int ox_,oy_; scope_offset(X,Y,S,&ox_,&oy_);
        int px=cx+ox_, py=cy+oy_, sz=k>=scope_n-6?3:2;
        XSetForeground(dpy,gc,mixc(c.black,hot,0.25+0.75*a));
        XFillRectangle(dpy,pm,gc,px-sz/2,py-sz/2,(unsigned)sz,(unsigned)sz);
    }
    /* tuning indicator: AFC offset, +-20 Hz full scale */
    int by=y0+S+6, bw=S-16, bx=x0+8; double off=scope_afc; if(off>20) off=20; if(off<-20) off=-20;
    XSetForeground(dpy,gc,c.grid); XDrawRectangle(dpy,pm,gc,bx,by,(unsigned)bw,6);
    int mid=bx+bw/2, ox=mid+(int)lrint(off/20.0*(bw/2));
    double ao=fabs(scope_afc); unsigned long bc=ao<5?c.green:ao<12?c.yellow:c.amber;
    XSetForeground(dpy,gc,bc); XFillRectangle(dpy,pm,gc,ox<mid?ox:mid,by+1,(unsigned)(abs(ox-mid)+1),5);
    XSetForeground(dpy,gc,c.text); XDrawLine(dpy,pm,gc,mid,by-2,mid,by+8);
    char t[24]; snprintf(t,sizeof t,"%+.1f Hz",scope_afc);
    XSetForeground(dpy,gc,c.muted); XDrawString(dpy,pm,gc,x0+(S-tw(t))/2,by+24,t,(int)strlen(t));
}
static void draw_waterfall_cursor(int x,int y,int w,int h) {
    if (w < 1 || h < 1) return;
    int tx=x_at_freq(tuned,0,w);
    int bw=(int)lrint(PSK_BW/span*w);
    if (bw<3) bw=3;
    XSetForeground(dpy,gc,c.red);
    XDrawLine(dpy,dst?dst:win,gc,x+tx,y,x+tx,y+h-1);
    XSetForeground(dpy,gc,c.acc);
    XDrawLine(dpy,dst?dst:win,gc,x+tx-bw/2,y,x+tx-bw/2,y+h-1);
    XDrawLine(dpy,dst?dst:win,gc,x+tx+bw/2,y,x+tx+bw/2,y+h-1);
    if(atomic_load(&afc_req) && atomic_load(&rx_open) && atomic_load(&tx_state)==0) {   /* where the AFC is actually locked */
        double fa=(double)atomic_load(&rx_freq_mhz)/1000.0;
        if(fabs(fa-tuned)>=0.5 && fa>=center-span/2 && fa<=center+span/2) {
            int ax=x_at_freq(fa,0,w);
            XSetForeground(dpy,gc,c.teal);
            XDrawLine(dpy,dst?dst:win,gc,x+ax,y,x+ax,y+h-1);
        }
    }
    for(int i=0;i<NCH;i++) {            /* the other channels */
        if(!chans[i].used||i==atomic_load(&act_ch)) continue;
        double fc=(double)(atomic_load(&chans[i].open)?atomic_load(&chans[i].freq_mhz):atomic_load(&chans[i].req_mhz))/1000.0;
        if(fc<center-span/2||fc>center+span/2) continue;
        int cx=x+x_at_freq(fc,0,w); char lb[4]; snprintf(lb,sizeof lb,"%d",i+1);
        XSetForeground(dpy,gc,c.green); XDrawLine(dpy,dst?dst:win,gc,cx,y,cx,y+h-1);
        txt(cx+4,y+12,lb,c.green);
    }
    last_cursor_x=tx;
    last_cursor_bw=bw;
    waterfall_screen_y=y;
    waterfall_screen_h=h;
}

/* Tuning redraw: spectrum has been removed; redraw the UI with the updated
   tuning marker and frequency readout. */
static void draw(void);
static void draw_tuning_change(double old_tuned) {
    (void)old_tuned;
    draw();
}

static void draw_waterfall(int x,int y,int w,int h) {
    if (w < 1 || h < 1) return;
    if (!waterfall || wf_width != w || wf_height != h) {
        fill(x,y,w,h,c.black);
        return;
    }

    /* Draw the entire waterfall to an off-screen pixmap first. A single
       XCopyArea presents the finished frame, avoiding visible scan-by-scan
       repainting of thousands of individual pixels in the live window. */
    if (!wf_pixmap) {
        wf_pixmap = XCreatePixmap(dpy, win, (unsigned)w, (unsigned)h,
                                  (unsigned)DefaultDepth(dpy, scr));
    }
    static int pix_w=0, pix_h=0;
    int pw=ui_s(w), ph=ui_s(h);                       /* screen pixels: the image is scaled here, not by the X server */
    if (pix_w != pw || pix_h != ph) {
        if (wf_pixmap) XFreePixmap(dpy, wf_pixmap);
        wf_pixmap = XCreatePixmap(dpy, win, (unsigned)w, (unsigned)h,
                                  (unsigned)DefaultDepth(dpy, scr));
        pix_w=pw; pix_h=ph;
    }

    /* One XPutImage instead of ~300k XSetForeground+XDrawPoint requests. */
    static XImage *wf_img=NULL;
    static int img_w=0, img_h=0;
    if (img_w != pw || img_h != ph) {
        if (wf_img) { XDestroyImage(wf_img); wf_img=NULL; }   /* also frees the pixel data */
        uint32_t *data=(uint32_t*)malloc((size_t)pw*(size_t)ph*4);
        if (data) {
            wf_img=XCreateImage(dpy,DefaultVisual(dpy,scr),(unsigned)DefaultDepth(dpy,scr),
                                ZPixmap,0,(char*)data,(unsigned)pw,(unsigned)ph,32,0);
            if (!wf_img) free(data);
            else if (wf_img->bits_per_pixel != 32) { XDestroyImage(wf_img); wf_img=NULL; }
        }
        img_w=pw; img_h=ph;
    }
    if (wf_img) {
        uint32_t *px=(uint32_t*)wf_img->data;
        for (int yy=0; yy<ph; yy++) {
            const unsigned char *row=waterfall+(size_t)ui_div(yy*2,ui_z)*(size_t)w;
            for (int xx=0; xx<pw; xx++) *px++=(uint32_t)wf_palette[row[xx*2/ui_z]];
        }
        XPutImage(dpy,wf_pixmap,gc,wf_img,0,0,0,0,(unsigned)pw,(unsigned)ph);
    } else {
        /* fallback for unusual visuals: slow per-pixel path */
        XSetForeground(dpy,gc,c.black);
        XFillRectangle(dpy,wf_pixmap,gc,0,0,(unsigned)w,(unsigned)h);
        for (int yy=0; yy<h; yy++) {
            for (int xx=0; xx<w; xx++) {
                unsigned char v=waterfall[(size_t)yy*(size_t)w+(size_t)xx];
                XSetForeground(dpy,gc,wf_palette[v]);
                XDrawPoint(dpy,wf_pixmap,gc,xx,yy);
            }
        }
    }

    for (int i=0; i<=5; i++) {                       /* time marks: short ticks on both edges, not lines across the signals */
        int yy=i*h/5;
        XSetForeground(dpy,gc,c.muted);
        XDrawLine(dpy,wf_pixmap,gc,0,yy,7,yy); XDrawLine(dpy,wf_pixmap,gc,w-8,yy,w,yy);
        if(i==0||i==5) continue;
        char t[16];
        snprintf(t,sizeof t,"%ds",i*10);
        XSetForeground(dpy,gc,c.black);
        XDrawString(dpy,wf_pixmap,gc,11,yy+5,t,(int)strlen(t));
        XSetForeground(dpy,gc,c.text);
        XDrawString(dpy,wf_pixmap,gc,10,yy+4,t,(int)strlen(t));
    }

    XSetForeground(dpy,gc,c.grid);
    XDrawRectangle(dpy,wf_pixmap,gc,0,0,(unsigned)(w-1),(unsigned)(h-1));

    draw_scope_pix(wf_pixmap,w);
    XCopyArea(dpy,wf_pixmap,dst?dst:win,gc,0,0,(unsigned)w,(unsigned)h,x,y);
    draw_waterfall_cursor(x,y,w,h);
}
/* Keep the visible range inside FMIN..FMAX. */
static void clamp_view(void) {
    if (span > FMAX-FMIN) span = FMAX-FMIN;
    if (span < 100.0) span = 100.0;
    if (center-span/2.0 < FMIN) center = FMIN+span/2.0;
    if (center+span/2.0 > FMAX) center = FMAX-span/2.0;
}
/* Frequency scale above the waterfall: a tick every 10 Hz, longer ticks every
   50 and 100 Hz, numbers every 100 Hz (finer when zoomed in, coarser if crowded). */
static void draw_freq_scale(int x,int y,int w) {
    if (w < 50) return;
    double lo=center-span/2.0, hi=center+span/2.0;
    int px10=(int)lrint(10.0/span*w);
    int lab=100;
    static const int steps[]={10,20,50,100,200,500};
    for (unsigned k=0;k<sizeof steps/sizeof steps[0];k++) {
        if ((double)steps[k]/span*w >= 44.0) { lab=steps[k]; break; }
        lab=steps[k];
    }
    fill(x-30,y-18,w+60,18,c.bg);
    for (int f=(int)ceil(lo/10.0)*10; f<=(int)hi; f+=10) {
        int tx=x_at_freq((double)f,x,w);
        int len=3; unsigned long col=c.grid;
        if (f%50==0) { len=6; col=c.muted; }
        if (f%100==0) { len=9; col=c.text; }
        if (px10<3 && f%50!=0) continue;                /* never draw a solid smear */
        line(tx,y-1-len,tx,y-1,col);
        if (f%lab==0) {
            char t[16]; snprintf(t,sizeof t,"%d",f);
            txt(tx-tw(t)/2,y-10,t,f%(lab*5)==0||lab>=500?c.text:c.muted);
        }
    }
    line(x,y-1,x+w,y-1,c.grid);
    { int mx=x_at_freq(tuned,x,w);                 /* tuning mark: a small amber pointer on the scale */
      if(mx>=x&&mx<=x+w) for(int k=0;k<6;k++) fill(mx-5+k,y-7+k,11-2*k,1,c.acc); }
}
/* Audio menu: INPUT (RX) on the left, OUTPUT (TX) on the right. The first output row "Same as input" is the default. */
#define AM_X 104
#define AM_Y 75
#define AM_CW 310
#define AM_TOP (AM_Y+30)
static int am_out_rows(void) { return 1+audio_out_count+(cfg_audio_out[0]&&audio_out_index()<0); }
static int am_height(void) { int r=audio_device_count>am_out_rows()?audio_device_count:am_out_rows(); return AM_TOP-AM_Y+r*25+6; }
static void draw_audio_menu_overlay(void) {
    if (!audio_menu) return;
    panel(AM_X,AM_Y,2*AM_CW,am_height(),c.panel2,c.grid); fill(AM_X+10,AM_Y,64,3,c.acc);
    txt_sp(AM_X+10,AM_Y+20,"INPUT (RX)",1,c.muted); txt_sp(AM_X+AM_CW+10,AM_Y+20,"OUTPUT (TX)",1,c.muted);
    line(AM_X+AM_CW,AM_Y+6,AM_X+AM_CW,AM_Y+am_height()-6,c.grid);
    for (int i=0; i<audio_device_count; i++) {
        if (i == audio_device_selected) sel_row(AM_X+4,AM_TOP+i*25,AM_CW-8,23);
        char t[48]; snprintf(t,sizeof t,"%.42s",audio_labels[i]); txt(AM_X+10,AM_TOP+16+i*25,t,c.text);
    }
    int sel=cfg_audio_out[0]?audio_out_index():-1, ox=AM_X+AM_CW;
    for (int r=0; r<am_out_rows(); r++) {
        char t[64];
        if(r==0) snprintf(t,sizeof t,"Same as input");
        else if(r<=audio_out_count) snprintf(t,sizeof t,"%.42s",audio_out_labels[r-1]);
        else snprintf(t,sizeof t,"Not found: %.31s",cfg_audio_out);
        int on=(r==0&&!cfg_audio_out[0])||(r>=1&&r-1==sel)||(r>audio_out_count);
        if(on) sel_row(ox+4,AM_TOP+r*25,AM_CW-8,23);
        txt(ox+10,AM_TOP+16+r*25,t,r>audio_out_count?c.yellow:c.text);
    }
}
#define SIZE_BX 154                                     /* the size button, from the right edge */
#define LVL_TBX (SIZE_BX+100)                           /* the TX level button, from the right edge */
#define BAND_TBX (LVL_TBX+100)                          /* the Band button, from the right edge */
static void draw_band_menu_overlay(void) {
    if (!band_menu) return;
    int x=width-BAND_TBX;
    panel(x,BM_Y,BM_W,band_menu_h(),c.panel2,c.grid); fill(x+10,BM_Y,64,3,c.acc);
    for (int i=0; i<BAND_N; i++) {
        char t[32]; snprintf(t,sizeof t,"%-5s %6.3f MHz",bands[i].name,(double)bands[i].hz/1e6);
        txt(x+14,BM_Y+4+i*BM_ROW+16,t,c.text);
    }
}
static int log_bar_y(void);
static void draw_decode_text_line(void);
static void draw_tx_line(void);
static void tx_button(int x,int y,int w,int h);
static int rx_rows(void) {
    int ty=112+WF_H+8+CTRL_H+8, order[NCH], n=ch_list(order);
    int maxr=(log_bar_y()-4-ty-24-62)/22; if(maxr<1) maxr=1;
    return n<maxr?n:maxr;
}
static int tx_dy(void) { return rx_rows()*22-22; }
static void draw_rig_dialog(void);
static void draw_macro_bar(void);
static void draw_log_bar(void);
static void draw_log_dialog(void);
static void draw_mac_dialog(void);
static void draw_pk_dialog(void);
static void draw_lk_dialog(void);
static void draw_lvl_dialog(void);
static void hq_click(int btn);
static void draw_rig_button(int x,int y,int w,int h);
static void draw(void);
/* The largest logical window up to w x h that fits the screen at the current size. */
static void ui_fit(int *w,int *h) {
    int mw=ui_u(DisplayWidth(dpy,scr)-80), mh=ui_u(DisplayHeight(dpy,scr)-80);    /* room for dock, panel, title bar */
    if(*w>mw) *w=mw;
    if(*h>mh) *h=mh;
    if(*w<MIN_W) *w=MIN_W;
    if(*h<MIN_H) *h=MIN_H;
}
static void ui_hints(void) {
    XSizeHints hints={0}; hints.flags=PMinSize; hints.min_width=ui_s(MIN_W); hints.min_height=ui_s(MIN_H); XSetWMNormalHints(dpy,win,&hints);
}
static void draw(void);
static void ui_toggle_size(void) {
    ui_z=ui_z==3?2:3;
    ui_set_font(dpy,gc);
    cfg_uiscale=ui_z==3?150:100; rig_cfg_save();
    if(buf_pm) { XFreePixmap(dpy,buf_pm); buf_pm=0; buf_w=buf_h=0; }
    int w=W0, h=H0; ui_fit(&w,&h); width=w; height=h;
    ui_hints(); XResizeWindow(dpy,win,(unsigned)ui_s(w),(unsigned)ui_s(h));
    draw();
}
static void draw_map(void);
static int map_on=0;                 /* the "who heard me" map covers the whole window */
static void draw_map(void);
static void draw(void) {
    begin_buf(0,0,width,height); full_buf=1;      /* whole frame off-screen, one copy at the end: no flicker */
    fill(0,0,width,height,c.bg);
    vgrad(0,0,width,35,30,32,36,20,21,24);
    { char vt[16]; snprintf(vt,sizeof vt,"v%s",DP_VERSION); txt(width-14-tw(vt),23,vt,c.muted); }
    button(width-SIZE_BX,6,90,22,ui_z==3?"Size 150%":"Size 100%",0);
    button(width-LVL_TBX,6,90,22,"TX level",lvl_dlg);
    button(width-BAND_TBX,6,90,22,"Band",band_menu);
    { static const int bars[5]={6,12,18,10,4};                                   /* logo: a little signal on the band */
      for(int i=0;i<5;i++) fill(14+i*5,26-bars[i],3,bars[i],i==2?c.acc:mixc_(c.panel2,c.acc,0.55)); }
    int bx_=txt_sp(46,23,"DIGIPAN",2,c.acc); bx_=txt_sp(bx_+6,23,"NEXT",2,c.text);
    fill(0,33,bx_+10,2,c.acc); fill(bx_+10,34,width-bx_-10,1,c.grid); fill(0,35,width,2,c.black);
    { int m_=atomic_load(&rx_mode), tn=tx_active(); unsigned long mc=m_==0?c.acc:(m_==1?c.teal:rgb(232,121,249));
      int cx=bx_+24;
      cx+=chip(cx,6,mode_name(m_),mc,1)+8;
      cx+=chip(cx,6,tn?"TX":"RX",tn?c.red:c.green,tn||audio_pcm)+8;
      if(pskr_on&&pskrep_loc_valid(my_loc)) chip(cx,6,"PSKR",c.teal,1);
    }
    fill(0,37,width,57,c.panel); line(0,93,width,93,c.black);
    txt_sp(16,63,"AUDIO",2,c.muted); { char al[40]; snprintf(al,sizeof al,"%.34s",audio_labels[audio_device_selected]); button(104,43,260,32,audio_menu?"Select audio":(audio_pcm?al:"Choose audio input"),audio_menu); }
    button(374,43,80,32,"Refresh",0);
    if(cfg_audio_out[0]) { int oi=audio_out_index(); char ol[80]; snprintf(ol,sizeof ol,oi>=0?"TX out: %.60s":"TX out: Not found: %.50s",oi>=0?audio_out_labels[oi]:cfg_audio_out); txt(104,89,ol,oi>=0?c.muted:c.yellow); }
    { char pb[32]; snprintf(pb,sizeof pb,"Colors: %s",wf_pal_name[wf_pal_idx]); button(470,43,116,32,pb,0); } { char mb[40]; snprintf(mb,sizeof mb,"Mode: %s",mode_name(atomic_load(&rx_mode))); button(596,43,150,32,mb,atomic_load(&rx_mode)!=0); }
    toggle_btn(770,43,140,32,"PSK Reporter",pskr_on);
    { /* tuning readout: amber seven-segment display, like the radio's VFO */
      int lx=width-170; txt_sp(lx-tw("TUNE")-16,63,"TUNE",2,c.muted);
      rfill(lx,43,150,32,4,rgb(22,17,9)); rborder(lx,43,150,32,4,c.accd);
      char hz[24]; snprintf(hz,sizeof hz,"%6.1f",tuned);
      int dw=11, dh=20, sw=seg7(0,0,dw,dh,hz,0,0,0);
      seg7(lx+150-30-sw,49,dw,dh,hz,c.acc,rgb(44,34,18),1);
      txt(lx+150-24,69,"Hz",mixc_(c.accd,c.acc,0.6)); }
    int left=48, plotw=width-66;
    int wy=112, wh=WF_H;
    draw_freq_scale(left,wy,plotw); draw_waterfall(left,wy,plotw,wh);
    int cy=wy+wh+8; fill(0,cy,width,CTRL_H,c.panel); line(0,cy,width,cy,c.grid); line(0,cy+CTRL_H-1,width,cy+CTRL_H-1,c.black);
    { char v[32]; int x_=txt_sp(16,cy+25,"CENTER",1,c.muted)+6; snprintf(v,sizeof v,"%.0f",center); txt(x_,cy+25,v,c.text);
      x_=txt_sp(x_+tw(v)+18,cy+25,"SPAN",1,c.muted)+6; snprintf(v,sizeof v,"%.0f Hz",span); txt(x_,cy+25,v,c.text); }
    { int maxc=(width-860-300)/7; if(maxc>0) { char rs[160]; snprintf(rs,sizeof rs,"%.*s",maxc,rig_status); txt(300,cy+25,rs,c.muted); } }
    toggle_btn(width-860,cy+5,90,31,"Auto RX",atomic_load(&auto_scan)&&atomic_load(&rx_mode)==0); button(width-760,cy+5,90,31,"Add ch",0); button(width-660,cy+5,90,31,"Macros",mac_dlg); draw_rig_button(width-560,cy+5,90,31); tx_button(width-460,cy+5,90,31); toggle_btn(width-360,cy+5,90,31,"AFC",atomic_load(&afc_req)); button(width-260,cy+5,90,31,"SNAP",0); toggle_btn(width-160,cy+5,90,31,"Auto TX",atomic_load(&tx_auto));
    int ty=cy+CTRL_H+8, th=height-ty-32; if(th<40)th=40;
    rfill(8,ty,width-16,th,8,c.black); rborder(8,ty,width-16,th,8,tx_active()?c.red:c.grid);
    draw_decode_text_line();
    draw_tx_line();
    fill(0,height-25,width,25,c.shade); line(0,height-25,width,height-25,c.grid);
    { int m_=atomic_load(&rx_mode); char sb[64]; snprintf(sb,sizeof sb,"%s baud",m_==1?"15.6":m_==2?"7.8":"31.25");
      int x_=txt_sp(14,height-8,mode_name(m_),1,m_==0?c.acc:m_==1?c.teal:rgb(232,121,249))+10; txt(x_,height-8,sb,c.muted);
      line(236,height-19,236,height-6,c.grid); }
    { int ok=strncmp(audio_status,"Audio OK",8)==0; lamp(254,height-12,3,ok?c.green:c.amber,1); txt(266,height-8,audio_status,ok?c.text:c.amber); }
    { char sb[40]; snprintf(sb,sizeof sb,"%s decoder",mode_name(atomic_load(&rx_mode))); txt(width-190,height-8,sb,c.muted); }
    draw_audio_menu_overlay();
    draw_band_menu_overlay();
    draw_macro_bar();
    draw_log_bar();
    draw_rig_dialog();
    draw_mac_dialog();
    draw_log_dialog();
    draw_pk_dialog();
    draw_lk_dialog();
    draw_lvl_dialog();
    if(map_on) draw_map();
    full_buf=0; end_buf();
    XFlush(dpy);
}
static void draw_tx_line_impl(void) {
    int cy=112+WF_H+8;
    int ty=cy+CTRL_H+8+tx_dy();
    XFontStruct *fs=ui_fs;
    int active=tx_active();
    unsigned long consumed=0;
    pthread_mutex_lock(&enc_mutex);
    if(atomic_load(&rx_mode)) { if(dx_enc) consumed=pskdx_enc_consumed(dx_enc); }
    else if(tx_enc) consumed=psk31_enc_consumed(tx_enc);
    pthread_mutex_unlock(&enc_mutex);
    fill(14,ty+52,width-28,56,c.black);
    line(14,ty+46,width-14,ty+46,c.grid);
    txt(20,ty+70,"TX",active?c.red:c.muted);
    int fit=(width-120-260)/7; if(fit<10) fit=10;
    if(fit>(int)sizeof tx_hist-1) fit=(int)sizeof tx_hist-1;
    unsigned long start=tx_typed>(unsigned long)fit?tx_typed-(unsigned long)fit:0;
    if(start<tx_view_start) start=tx_view_start;
    char sent[sizeof tx_hist], pend[sizeof tx_hist]; int ns=0, np=0;
    for(unsigned long i=start;i<tx_typed;i++) {
        char ch=tx_hist[i%sizeof tx_hist];
        if(ch=='\r'||ch=='\n'||ch=='\t') ch=' ';
        if(i<consumed) sent[ns++]=ch; else pend[np++]=ch;
    }
    sent[ns]=0; pend[np]=0;
    int x0=50, sw=fs?XTextWidth(fs,sent,ns):ns*7;
    txt(x0,ty+70,sent,c.green);
    txt(x0+sw,ty+70,pend,c.yellow);
    if(active) { int pw=fs?XTextWidth(fs,pend,np):np*7; txt(x0+sw+pw,ty+70,"_",c.text); }
    char m[sizeof tx_msg];
    pthread_mutex_lock(&tx_msg_mutex); snprintf(m,sizeof m,"%s",tx_msg); pthread_mutex_unlock(&tx_msg_mutex);
    button(width-76,ty+58,56,22,"Clear",0);
    if(m[0]) txt(width-420,ty+70,m,strstr(m,"FAIL")?c.red:c.yellow);
    else if(!active) txt(width-420,ty+70,"TX button / F1: start   Esc: abort",c.muted);
}
static void draw_tx_line(void) {
    int ty=112+WF_H+8+CTRL_H+8+tx_dy();
    begin_buf(14,ty+44,width-28,66); fill(14,ty+44,width-28,66,c.black);
    draw_tx_line_impl();
    end_buf();
}
static void tx_button(int x,int y,int w,int h) {
    int on=tx_active();
    if(on) { rfill(x,y+1,w,h,5,rgb(90,20,18)); rfill(x,y,w,h-1,5,c.red); }
    else key_body(x,y,w,h,0);
    { const char *l=on?"TX ON":"TX"; int t=tw(l), tx_=x+(w-t)/2+6;
      lamp(tx_-10,y+h/2-1,3,on?rgb(255,236,230):c.red,on); txt(tx_,y+h/2+4,l,on?rgb(255,255,255):c.text); }
}
/* ---------- radio setup dialog ---------- */
#define DLG_W 640
#define DLG_H 488
#define DLG_Y 100
#define DLG_ROWS 8
static char *rig_field(size_t *max) {
    if(rig_focus==0) { *max=20; return my_call; }
    if(rig_focus==2) { *max=90; return cfg_port; }
    *max=40; return rig_filter;
}
static void ed_reset(void);
static void rig_dlg_open(void) {
    rig_load_models(); rig_scan_ports();
    rig_filter[0]=0; rig_refilter();
    int i=rig_vis_index();
    rig_scroll=i>=0?(i>3?i-3:0):0;
    if(rig_scroll>rig_nvis-DLG_ROWS) rig_scroll=rig_nvis-DLG_ROWS;
    if(rig_scroll<0) rig_scroll=0;
    rig_focus=1; rig_dlg=1; ed_reset();
}
static void rig_dlg_close(void) { rig_dlg=0; rig_cfg_save(); }
/* ---------- single-line text editing, shared by every input field ----------
   One cursor for the field that has the focus. It follows the buffer: when another buffer (or a buffer whose length was
   changed from outside, e.g. auto-fill) is used the cursor goes to the end. Keys: Left/Right, Home/End, Delete, BackSpace,
   typing inserts at the cursor; a mouse click puts the cursor at the clicked character. */
static char *ed_buf=NULL; static size_t ed_pos=0, ed_len=0;
static void ed_reset(void) { ed_buf=NULL; }                     /* focus moved: next use starts with the cursor at the end */
static int ed_cw(void) { int w=tw("0"); return w>0?w:7; }     /* character cell width */
static size_t ed_where(const char *f) { size_t n=strlen(f); return (f==ed_buf&&ed_len==n&&ed_pos<=n)?ed_pos:n; }
static void ed_set(char *f,size_t p) { ed_buf=f; ed_len=strlen(f); ed_pos=p<=ed_len?p:ed_len; }
static size_t ed_off(size_t pos,size_t fit) { return pos>fit?pos-fit:0; }         /* first visible character */
/* Cursor/editing keys. Returns 1 if the key was one of them; *chg=1 when the text changed. */
static int ed_key(char *f,KeySym ks,int *chg) {
    size_t n=strlen(f), p=ed_where(f);
    switch(ks) {
    case XK_Left: case XK_KP_Left: ed_set(f,p?p-1:0); return 1;
    case XK_Right: case XK_KP_Right: ed_set(f,p<n?p+1:n); return 1;
    case XK_Home: case XK_KP_Home: ed_set(f,0); return 1;
    case XK_End: case XK_KP_End: ed_set(f,n); return 1;
    case XK_BackSpace: if(p) { memmove(f+p-1,f+p,n-p+1); ed_set(f,p-1); *chg=1; } return 1;
    case XK_Delete: case XK_KP_Delete: if(p<n) { memmove(f+p,f+p+1,n-p); ed_set(f,p); *chg=1; } return 1;
    default: return 0;
    }
}
/* Inserts one character at the cursor (buffer size mx incl. the terminating NUL). Returns 1 if it fitted. */
static int ed_put(char *f,size_t mx,char ch) {
    size_t n=strlen(f), p=ed_where(f);
    if(n+1>=mx) return 0;
    memmove(f+p+1,f+p,n-p+1); f[p]=ch; ed_set(f,p+1); return 1;
}
/* Mouse click in a field of width w: rx = click x relative to the field's left edge. */
static void ed_click(char *f,int rx,int w) {
    int cw=ed_cw(); size_t fit=(size_t)((w-12)/cw), n=strlen(f);
    size_t off=(f==ed_buf)?ed_off(ed_where(f),fit):0;
    long k=(long)off+(rx-6+cw/2)/cw; if(rx-6<0) k=(long)off; if(k<0) k=0; if(k>(long)n) k=(long)n;
    ed_set(f,(size_t)k);
}
static int ed_mask=0;                                           /* 1: draw the text as stars (password) */
static void edit_box(int x,int y,int w,int h,const char *s,int focus,unsigned long col) {
    rfill(x,y,w,h,4,c.black); rborder(x,y,w,h,4,focus?c.acc:c.grid);
    int cw=ed_cw(); size_t fit=(size_t)((w-12)/cw), n=strlen(s);
    size_t pos=ed_where(s), off=focus?ed_off(pos,fit):0;
    char t[200]; snprintf(t,sizeof t,"%.*s",(int)(fit<190?fit:190),s+(off<=n?off:n));
    if(ed_mask) for(char *q=t;*q;q++) *q='*';
    txt(x+6,y+h/2+5,t,col);
    if(focus) { int cx=x+6+(int)(pos-off)*cw; line(cx,y+5,cx,y+h-5,c.acc); }
}
static void field_box(int x,int y,int w,int h,const char *s,int focus) { edit_box(x,y,w,h,s,focus,c.text); }
/* Redraw of an open dialog after a key/click: only the dialog rectangle is repainted, buffered off-screen (no flicker, the
   waterfall and the rest of the window are untouched). If the event opened or closed a dialog, or asked for it (dlg_full),
   the whole window is redrawn instead. */
static int dlg_full=0;
static void dlg_redraw(int state_changed,void (*fn)(void),int h) {
    if(state_changed||dlg_full) { dlg_full=0; draw(); return; }
    begin_buf((width-DLG_W)/2,DLG_Y,DLG_W,h); fn(); end_buf(); XFlush(dpy);
}
static void draw_rig_dialog(void) {
    if(!rig_dlg) return;
    int dx=(width-DLG_W)/2, dy=DLG_Y;
    dlg_frame(dx,dy,DLG_W,DLG_H);
    txt(dx+20,dy+26,"Radio / CAT setup",c.text);
    txt(dx+DLG_W-250,dy+26,"Tab: next field   Esc: close",c.muted);
    txt(dx+20,dy+63,"Callsign",c.text); field_box(dx+90,dy+44,150,28,my_call,rig_focus==0);
    txt(dx+270,dy+63,"CAT",c.text); button(dx+310,dy+44,160,28,cfg_cat?"On (Hamlib rigctld)":"Off",cfg_cat);
    txt(dx+480,dy+63,cfg_cat?"frequency, PTT":"no frequency",c.muted);
    char hd[80]; snprintf(hd,sizeof hd,"Radio model - type to search (%d of %d)",rig_nvis,rig_nmodels);
    txt(dx+20,dy+100,hd,c.text);
    field_box(dx+20,dy+108,600,28,rig_filter,rig_focus==1);
    int ly=dy+142;
    fill(dx+20,ly,600,DLG_ROWS*22+4,c.black); rect(dx+20,ly,600,DLG_ROWS*22+4,c.grid);
    if(rig_nmodels==0) txt(dx+30,ly+20,"No model list: rigctl not found. Install Hamlib, or type a model number and press Apply.",c.yellow);
    for(int r=0;r<DLG_ROWS;r++) {
        int i=rig_scroll+r; if(i>=rig_nvis) break;
        const RigModel *m=&rig_models[rig_vis[i]];
        int sel=(m->id==cfg_model);
        if(sel) sel_row(dx+22,ly+2+r*22,596,22);
        char row[120]; snprintf(row,sizeof row,"%5d  %s",m->id,m->name);
        txt(dx+30,ly+18+r*22,row,c.text);
    }
    if(rig_nvis>DLG_ROWS) {   /* scroll thumb */
        int th=(DLG_ROWS*22)*DLG_ROWS/rig_nvis; if(th<12) th=12;
        int ty=ly+2+(DLG_ROWS*22-th)*rig_scroll/(rig_nvis-DLG_ROWS);
        fill(dx+612,ty,5,th,c.muted);
    }
    char sl[120]; snprintf(sl,sizeof sl,"Selected: %s",cfg_model>0?cfg_model_name:"(none)");
    txt(dx+20,dy+340,sl,c.acc);
    txt(dx+20,dy+371,"Port",c.text); field_box(dx+60,dy+352,300,28,cfg_port,rig_focus==2);
    button(dx+370,dy+352,60,28,"Next",0);
    txt(dx+450,dy+371,"Baud",c.text);
    char bs[16]; if(cfg_baud>0) snprintf(bs,sizeof bs,"%d",cfg_baud); else snprintf(bs,sizeof bs,"Default"); button(dx+500,dy+352,100,28,bs,0);
    txt(dx+20,dy+407,"PTT",c.text);
    for(int i=0;i<4;i++) button(dx+60+i*62,dy+388,58,28,ptt_names[i],cfg_ptt==i);
    txt(dx+320,dy+407,"Keep on",c.text);
    toggle_btn(dx+390,dy+388,90,28,"DTR +V",cfg_force_dtr&&cfg_ptt!=3); toggle_btn(dx+490,dy+388,90,28,"RTS +V",cfg_force_rts&&cfg_ptt!=2);
    int maxc=(DLG_W-40)/7; char st[200]; snprintf(st,sizeof st,"%.*s",maxc,rig_status);
    txt(dx+20,dy+438,st,strstr(rig_status,"FAIL")?c.red:strstr(rig_status,"OK")?c.green:(strstr(rig_status,"fail")||strstr(rig_status,"not")||strstr(rig_status,"Select")||strstr(rig_status,"Stop")||strstr(rig_status,"needs")||strstr(rig_status,"cannot"))?c.yellow:c.text);
    int busy=atomic_load(&rig_busy);
    button(dx+20,dy+448,100,28,busy?"Wait...":"Apply",!busy); button(dx+130,dy+448,110,28,"Disconnect",0); button(dx+250,dy+448,130,28,"Test PTT (1 s)",0); button(dx+390,dy+448,80,28,"Close",0);
}
static void rig_dlg_apply(void) {
    if(cfg_model<=0 && rig_nmodels==0 && rig_is_numeric(rig_filter)) { cfg_model=atoi(rig_filter); snprintf(cfg_model_name,sizeof cfg_model_name,"model %d",cfg_model); cfg_cat=1; }
    rig_cfg_save();
    rig_job(0);
}
static int rig_hit(int rx,int ry,int x,int y,int w,int h) { return rx>=x&&rx<x+w&&ry>=y&&ry<y+h; }
static void rig_dlg_click(int bx,int by,int btn) {
    int rx=bx-(width-DLG_W)/2, ry=by-DLG_Y;
    if(btn==4||btn==5) { rig_scroll+=btn==4?-3:3; if(rig_scroll>rig_nvis-DLG_ROWS) rig_scroll=rig_nvis-DLG_ROWS; if(rig_scroll<0) rig_scroll=0; return; }
    if(btn!=1) return;
    if(rig_hit(rx,ry,90,44,150,28)) { rig_focus=0; ed_click(my_call,rx-90,150); }
    else if(rig_hit(rx,ry,310,44,160,28)) { cfg_cat=!cfg_cat; if(!cfg_cat&&cfg_ptt==1) cfg_ptt=0; }
    else if(rig_hit(rx,ry,20,108,600,28)) { rig_focus=1; ed_click(rig_filter,rx-20,600); }
    else if(rig_hit(rx,ry,20,142,600,DLG_ROWS*22+4)) { int i=rig_scroll+(ry-142-2)/22; if(i>=0&&i<rig_nvis) { rig_select_vis(i); cfg_cat=1; } }
    else if(rig_hit(rx,ry,60,352,300,28)) { rig_focus=2; ed_click(cfg_port,rx-60,300); }
    else if(rig_hit(rx,ry,370,352,60,28)) {
        if(rig_nports==0) rig_scan_ports();
        if(rig_nports==0) snprintf(rig_status,sizeof rig_status,NO_PORTS_MSG);
        else { int k=-1; for(int i=0;i<rig_nports;i++) if(!strcmp(rig_ports[i],cfg_port)) k=i; snprintf(cfg_port,sizeof cfg_port,"%.90s",rig_ports[(k+1)%rig_nports]); }
    }
    else if(rig_hit(rx,ry,500,352,100,28)) {
        int k=0; for(int i=0;i<NBAUDS;i++) if(rig_bauds[i]==cfg_baud) k=i;
        cfg_baud=rig_bauds[(k+1)%NBAUDS];
    }
    else if(ry>=388&&ry<416&&rx>=60&&rx<60+4*62) {
        int i=(rx-60)/62;
        cfg_ptt=i;
        if(i==1&&!cfg_cat) snprintf(rig_status,sizeof rig_status,"PTT = CAT needs CAT: On");
        else if(i>=2) snprintf(rig_status,sizeof rig_status,cfg_cat?"PTT: Hamlib switches %s on the CAT port":"PTT: %s line of the port, without CAT",ptt_names[i]);
    }
    else if(rig_hit(rx,ry,390,388,90,28)) {
        if(cfg_ptt==3) snprintf(rig_status,sizeof rig_status,"DTR is the PTT line - it cannot be kept on");
        else cfg_force_dtr=!cfg_force_dtr;
    }
    else if(rig_hit(rx,ry,490,388,90,28)) {
        if(cfg_ptt==2) snprintf(rig_status,sizeof rig_status,"RTS is the PTT line - it cannot be kept on");
        else cfg_force_rts=!cfg_force_rts;
    }
    else if(rig_hit(rx,ry,20,448,100,28)) rig_dlg_apply();
    else if(rig_hit(rx,ry,130,448,110,28)) {
        if(tx_active()) snprintf(rig_status,sizeof rig_status,"Stop the transmission first");
        else if(!atomic_load(&rig_busy)) { cfg_cat=0; cfg_ptt=0; rig_cfg_save(); rig_job(0); }
    }
    else if(rig_hit(rx,ry,250,448,130,28)) { rig_cfg_save(); rig_job(1); }
    else if(rig_hit(rx,ry,390,448,80,28)) rig_dlg_close();
}
static void rig_dlg_key(KeySym ks,const char *kb,int kl) {
    if(ks==XK_Escape) { rig_dlg_close(); return; }
    if(ks==XK_Tab||ks==XK_ISO_Left_Tab) { rig_focus=(rig_focus+1)%3; ed_reset(); return; }
    if(ks==XK_Return||ks==XK_KP_Enter) { rig_dlg_apply(); return; }
    if(ks==XK_Up||ks==XK_Down||ks==XK_Prior||ks==XK_Next) {
        int i=rig_vis_index(), d=ks==XK_Up?-1:ks==XK_Down?1:ks==XK_Prior?-DLG_ROWS:DLG_ROWS;
        rig_select_vis(i<0?(d>0?0:rig_nvis-1):i+d); if(cfg_model>0) cfg_cat=1;
        return;
    }
    size_t mx; char *f=rig_field(&mx); int chg=0;
    if(ed_key(f,ks,&chg)) { if(chg&&rig_focus==1) { rig_scroll=0; rig_refilter(); } return; }
    for(int i=0;i<kl;i++) {
        char ch=kb[i]; if(ch<32||ch>126) continue;
        if(rig_focus==0) { if(ch>='a'&&ch<='z') ch=(char)(ch-32); if(!((ch>='A'&&ch<='Z')||(ch>='0'&&ch<='9')||ch=='/')) continue; }
        if(ed_put(f,mx,ch)) chg=1;
    }
    if(rig_focus==1&&chg) { rig_scroll=0; rig_refilter(); }
}
static void draw_rig_button(int x,int y,int w,int h) { toggle_btn(x,y,w,h,"Radio",rig_enabled); }
/* ---------- macros (F1..F8) ---------- */
#define DLG_MH 420
static void mac_defaults(void) {
    static const char *lab[NMAC]={"CQ","Answer","QSO","73","QRZ?","AGN","BTU","Info"};
    static const char *txt_[NMAC]={
        "CQ CQ CQ de %M %M %M pse k\\n",
        "%C %C de %M %M pse k\\n",
        "%C de %M tnx fer call. Name is %N, QTH %Q. Hw? %C de %M k\\n",
        "%C de %M tnx QSO, 73 73 e e\\n",
        "QRZ? de %M k\\n",
        "%C de %M pse agn agn k\\n",
        "%C de %M btu k\\n",
        "Name %N, QTH %Q. Rig: ___, ant: ___, pwr: ___ W. %C de %M k\\n"};
    for(int i=0;i<NMAC;i++) { snprintf(mac_label[i],sizeof mac_label[0],"%s",lab[i]); snprintf(mac_text[i],sizeof mac_text[0],"%s",txt_[i]); }
}
/* 0 = ok; otherwise a message in err */
static int mac_expand(const char *src,char *out,size_t n,const char **err) {
    size_t o=0;
    for(const char *p=src;*p&&o+8<n;p++) {
        const char *rep=NULL;
        if(*p=='%'&&p[1]) {
            p++;
            if(*p=='M') { if(!my_call[0]) { *err="Set your callsign (Radio button)"; return -1; } rep=my_call; }
            else if(*p=='C') { if(!his_call[0]) { *err="Enter the other callsign in the Call field"; return -1; } rep=his_call; }
            else if(*p=='N') { if(!mac_name[0]) { *err="Set your name in Macros"; return -1; } rep=mac_name; }
            else if(*p=='Q') { if(!mac_qth[0]) { *err="Set your QTH in Macros"; return -1; } rep=mac_qth; }
            else if(*p=='O') { if(!lg_name[0]) { *err="Enter the other station's name (Name field)"; return -1; } rep=lg_name; }
            else if(*p=='L') { if(!lg_qth[0]) { *err="Enter the other station's QTH (QTH field)"; return -1; } rep=lg_qth; }
            else if(*p=='%') rep="%";
            else { out[o++]='%'; out[o++]=*p; continue; }
            for(;*rep&&o+8<n;rep++) out[o++]=*rep;
        } else if(*p=='\\'&&p[1]=='n') { out[o++]='\r'; out[o++]='\n'; p++; }
        else out[o++]=*p;
    }
    out[o]=0; return 0;
}
static void mac_fire(int i) {
    char out[600]; const char *err="";
    if(i<0||i>=NMAC) return;
    if(mac_expand(mac_text[i],out,sizeof out,&err)!=0) { tx_set_msg(err); return; }
    if(atomic_load(&tx_state)==0 || atomic_load(&tx_req)) {
        if(!atomic_load(&tx_req)) tx_toggle();
        tx_type(out);
    }
}
#define MB_H 30
static int mac_bar_y(void) { return height-66; }
static int mac_btn_w(void) { int w=(width-28-7*4)/NMAC; return w>130?130:w; }
static void draw_macro_bar(void) {
    int by=mac_bar_y();
    fill(8,by-4,width-16,MB_H+8,c.panel);
    int bw=mac_btn_w();
    for(int i=0;i<NMAC;i++) {
        int x=14+i*(bw+4); char k[4], t[40]; int fit=(bw-12)/7; if(fit<2) fit=2;
        snprintf(k,sizeof k,"F%d",i+1); snprintf(t,sizeof t,"%.*s",fit>4?fit-3:1,mac_label[i]);
        button(x,by,bw,MB_H,"",0);                                            /* key cap: F-number in amber, then the label */
        int kw=tw(k), lw=tw(t), x_=x+(bw-kw-6-lw)/2; if(x_<x+6) x_=x+6;
        txt(x_,by+MB_H/2+4,k,c.acc); txt(x_+kw+6,by+MB_H/2+4,t,c.text);
    }
}
/* returns 1 if the click was consumed */
static int mac_bar_click(int x,int y,int btn) {
    int by=mac_bar_y();
    if(y>=by&&y<by+MB_H) {
        int bw=mac_btn_w();
        for(int i=0;i<NMAC;i++) {
            int bx=14+i*(bw+4);
            if(x>=bx&&x<bx+bw) {
                if(btn==1) mac_fire(i);
                else if(btn==3) { mac_sel=i; mac_focus=0; mac_dlg=1; ed_reset(); }
                return 1;
            }
        }
    }
    return 0;
}
static char *mac_field(size_t *max) {
    if(mac_focus==0) { *max=sizeof mac_label[0]; return mac_label[mac_sel]; }
    if(mac_focus==1) { *max=sizeof mac_text[0]; return mac_text[mac_sel]; }
    if(mac_focus==2) { *max=sizeof mac_name; return mac_name; }
    *max=sizeof mac_qth; return mac_qth;
}
static void draw_mac_dialog(void) {
    if(!mac_dlg) return;
    int dx=(width-DLG_W)/2, dy=DLG_Y;
    dlg_frame(dx,dy,DLG_W,DLG_MH);
    txt(dx+20,dy+26,"Macros (F1-F8)",c.text);
    txt(dx+DLG_W-330,dy+26,"Tab: next field   Esc: close",c.muted);
    for(int i=0;i<NMAC;i++) {
        int y=dy+38+i*24;
        if(i==mac_sel) sel_row(dx+20,y,600,23);
        char row[160]; snprintf(row,sizeof row,"F%d  %-10.10s %.70s",i+1,mac_label[i],mac_text[i]);
        txt(dx+28,y+16,row,c.text);
    }
    txt(dx+20,dy+251,"Label",c.text); field_box(dx+80,dy+232,160,28,mac_label[mac_sel],mac_focus==0);
    txt(dx+20,dy+291,"Text",c.text);
    field_box(dx+80,dy+272,540,28,mac_text[mac_sel],mac_focus==1);
    txt(dx+20,dy+322,"%M my call %C other call %N my name %Q my QTH %O his name %L his QTH \\n newline",c.muted);
    txt(dx+20,dy+361,"Name",c.text); field_box(dx+70,dy+342,150,28,mac_name,mac_focus==2);
    txt(dx+250,dy+361,"QTH",c.text); field_box(dx+290,dy+342,200,28,mac_qth,mac_focus==3);
    button(dx+20,dy+382,80,28,"Close",1); button(dx+110,dy+382,150,28,"Reset defaults",0);
    txt(dx+280,dy+401,"Right-click a macro button to edit it",c.muted);
}
static void mac_dlg_close(void) { mac_dlg=0; rig_cfg_save(); }
static void mac_dlg_click(int bx,int by,int btn) {
    int rx=bx-(width-DLG_W)/2, ry=by-DLG_Y;
    if(btn!=1) return;
    if(rig_hit(rx,ry,20,38,600,NMAC*24)) mac_sel=(ry-38)/24;
    else if(rig_hit(rx,ry,80,232,160,28)) { mac_focus=0; ed_click(mac_label[mac_sel],rx-80,160); }
    else if(rig_hit(rx,ry,80,272,540,28)) { mac_focus=1; ed_click(mac_text[mac_sel],rx-80,540); }
    else if(rig_hit(rx,ry,70,342,150,28)) { mac_focus=2; ed_click(mac_name,rx-70,150); }
    else if(rig_hit(rx,ry,290,342,200,28)) { mac_focus=3; ed_click(mac_qth,rx-290,200); }
    else if(rig_hit(rx,ry,20,382,80,28)) mac_dlg_close();
    else if(rig_hit(rx,ry,110,382,150,28)) mac_defaults();
}
static void mac_dlg_key(KeySym ks,const char *kb,int kl) {
    if(ks==XK_Escape||ks==XK_Return||ks==XK_KP_Enter) { mac_dlg_close(); return; }
    if(ks==XK_Tab) { mac_focus=(mac_focus+1)%4; ed_reset(); return; }
    if(ks==XK_Up) { if(mac_sel>0) mac_sel--; return; }
    if(ks==XK_Down) { if(mac_sel<NMAC-1) mac_sel++; return; }
    size_t mx; char *f=mac_field(&mx); int chg=0;
    if(ed_key(f,ks,&chg)) return;
    for(int i=0;i<kl;i++) { char ch=kb[i]; if(ch>=32&&ch<=126) ed_put(f,mx,ch); }
}
/* ---------- PSK Reporter: upload of heard stations + "who heard me" ---------- */
static int is_callsign(const char *w);
#define PK_MAX 300
static pskrep_hit pk_hits[PK_MAX]; static int pk_nh=0; static char pk_msg[120]="Press Refresh";
static pthread_mutex_t pk_mu=PTHREAD_MUTEX_INITIALIZER;
static atomic_int pk_busy=0, pk_done=0; static time_t pk_last=0;
static const int pk_mins[4]={30,60,180,360};
static void pskr_apply(void) {
    if(!pskr) return;
    pskrep_set_station(pskr,my_call,my_loc,my_ant);
    pskrep_set_test(pskr,pskr_test);
    pskrep_set_enabled(pskr,pskr_on&&pskrep_loc_valid(my_loc)&&my_call[0]);
}
static void *pk_thread(void *unused) {
    (void)unused;
    pskrep_hit tmp[PK_MAX]; char err[100]="";
    int n=pskrep_heard(my_call,pk_mins[pk_range],pk_contact,tmp,PK_MAX,err,sizeof err);
    pthread_mutex_lock(&pk_mu);
    if(n>=0) { memcpy(pk_hits,tmp,sizeof(pskrep_hit)*(size_t)n); pk_nh=n; snprintf(pk_msg,sizeof pk_msg,"%d report(s) in the last %d min",n,pk_mins[pk_range]); }
    else snprintf(pk_msg,sizeof pk_msg,"%.110s",err);
    pthread_mutex_unlock(&pk_mu);
    atomic_store(&pk_busy,0); atomic_store(&pk_done,1);
    return NULL;
}
static void pk_refresh(void) {
    if(atomic_load(&pk_busy)) return;
    pthread_mutex_lock(&pk_mu);
    time_t now=time(NULL);
    if(!my_call[0]) snprintf(pk_msg,sizeof pk_msg,"Set callsign in Radio window");
    else if(pk_last&&now-pk_last<300) snprintf(pk_msg,sizeof pk_msg,"Next query allowed in %ld s",(long)(300-(now-pk_last)));
    else { pk_last=now; atomic_store(&pk_busy,1); snprintf(pk_msg,sizeof pk_msg,"Querying PSK Reporter...");
           pthread_t t; if(pthread_create(&t,NULL,pk_thread,NULL)==0) pthread_detach(t); else atomic_store(&pk_busy,0); }
    pthread_mutex_unlock(&pk_mu);
}
static char *pk_field(size_t *mx) {
    switch(pk_focus) { case 0: *mx=sizeof my_loc; return my_loc; case 1: *mx=sizeof my_ant; return my_ant; case 2: *mx=sizeof pk_contact; return pk_contact; default: *mx=sizeof pk_dial; return pk_dial; }
}
#define PK_H 500
static void draw_pk_dialog(void) {
    if(!pk_dlg) return;
    int dx=(width-DLG_W)/2, dy=DLG_Y;
    dlg_frame(dx,dy,DLG_W,PK_H);
    txt(dx+20,dy+26,"PSK Reporter",c.text);
    txt(dx+DLG_W-250,dy+26,"Tab: next field   Esc: close",c.muted);
    toggle_btn(dx+20,dy+44,170,28,"Upload spots",pskr_on);
    { int q=0,sent=0; time_t lt=0; char st[100]; pskrep_stats(pskr,&q,&sent,&lt,st,sizeof st);
      char ln[160]; snprintf(ln,sizeof ln,"sent %d, queued %d - %.60s",sent,q,st); { size_t ll=strlen(ln); while(ll>3 && tw(ln)>DLG_W-100-8-205) ln[--ll]=0; } txt(dx+205,dy+63,ln,c.muted); }
    button(dx+DLG_W-100,dy+44,80,28,"Close",1);
    txt(dx+20,dy+103,"Locator",c.text); field_box(dx+90,dy+84,100,28,my_loc,pk_focus==0);
    txt(dx+205,dy+103,"Antenna",c.text); field_box(dx+270,dy+84,350,28,my_ant,pk_focus==1);
    txt(dx+20,dy+143,"Contact",c.text); field_box(dx+90,dy+124,250,28,pk_contact,pk_focus==2);
    txt(dx+355,dy+143,"Dial MHz",c.text); field_box(dx+430,dy+124,110,28,pk_dial,pk_focus==3);
    { const char *w=!pskrep_loc_valid(my_loc)?"Enter your locator (e.g. JN97 or JN97ab) to enable reporting":
        rig_enabled?"Dial frequency is read from the radio (CAT). Reports are sent in BPSK31 mode only.":"No CAT: enter the dial frequency (MHz, USB) above. Reports are sent in BPSK31 mode only.";
      txt(dx+20,dy+176,w,pskrep_loc_valid(my_loc)?c.muted:c.amber); }
    line(dx+20,dy+190,dx+DLG_W-20,dy+190,c.grid);
    txt(dx+20,dy+212,"Who heard me",c.acc);
    button(dx+130,dy+196,90,26,"Refresh",0);
    { char rb[24]; snprintf(rb,sizeof rb,"last %d min",pk_mins[pk_range]); button(dx+230,dy+196,110,26,rb,0); }
    pthread_mutex_lock(&pk_mu);
    { char m[130]; snprintf(m,sizeof m,"%.100s",pk_msg); { size_t ml=strlen(m); while(ml>3 && tw(m)>DLG_W-350-20) m[--ml]=0; }
      txt(dx+350,dy+214,m,atomic_load(&pk_busy)?c.yellow:c.muted); }
    button(dx+DLG_W-100,dy+228,80,24,"Map",0);
    txt(dx+20,dy+244,"UTC    Station       Loc      km    SNR   kHz",c.muted);
    double la0=0,lo0=0; int mine=pskrep_loc_ll(my_loc,&la0,&lo0);
    for(int i=0;i<pk_nh&&i<10;i++) {
        const pskrep_hit *h=&pk_hits[i]; struct tm g; time_t tt=h->t; gmtime_r(&tt,&g);
        char dist[16]="-", snr[12]="-"; double la,lo;
        if(mine&&pskrep_loc_ll(h->locator,&la,&lo)) snprintf(dist,sizeof dist,"%.0f",pskrep_dist_km(la0,lo0,la,lo));
        if(h->has_snr) snprintf(snr,sizeof snr,"%+d",h->snr);
        char row[160]; snprintf(row,sizeof row,"%02d:%02d  %-12.12s  %-6.6s %6s  %4s  %.1f",g.tm_hour,g.tm_min,h->receiver,h->locator,dist,snr,h->freq_hz/1000.0);
        txt(dx+20,dy+266+i*22,row,c.text);
    }
    if(pk_nh>10) { char more[40]; snprintf(more,sizeof more,"... and %d more",pk_nh-10); txt(dx+20,dy+266+10*22,more,c.muted); }
    pthread_mutex_unlock(&pk_mu);
}
static void pk_dlg_close(void) { pk_dlg=0; rig_cfg_save(); }
/* ---------- map of the stations that heard me: a full window view above the PSK Reporter window ---------- */
#define MAP_TOP 42
#define MAP_BOT 24
#define EARTH_KM 6371.0
static int map_world=0, map_touched=0, map_drag=0, map_dirty=0;
static double map_z=100, map_cx=0, map_cy=0;              /* pixels per radian, plane point in the middle of the view */
static int map_mx=-1, map_my=-1, map_px, map_py;          /* pointer, last drag position */
typedef struct { pskrep_hit h; double x, y, km, brg; int sx, sy; } MapSt;
static MapSt map_st[PK_MAX]; static int map_ns=0, map_noloc=0, map_hover=-1;
static int map_near(int x,int y) {                        /* the station under the pointer, -1 if none */
    int hit=-1; double best=9;
    for(int i=0;i<map_ns;i++) { double d=hypot(x-map_st[i].sx,y-map_st[i].sy); if(d<best) { best=d; hit=i; } }
    return hit;
}
static double map_vw(void) { return width; }
static double map_vh(void) { int h=height-MAP_TOP-MAP_BOT; return h>50?h:50; }
static double map_sx(double X) { return map_vw()/2+(X-map_cx)*map_z; }
static double map_sy(double Y) { return MAP_TOP+map_vh()/2-(Y-map_cy)*map_z; }
static void map_seg(double x1,double y1,double x2,double y2,unsigned long col) {
    if(!wm_clip(&x1,&y1,&x2,&y2,0,MAP_TOP,width-1,MAP_TOP+map_vh())) return;   /* also keeps the coordinates small when zoomed in */
    line((int)lrint(x1),(int)lrint(y1),(int)lrint(x2),(int)lrint(y2),col);
}
static void map_coast(double la0,double lo0) {
    unsigned long coast=mixc_(c.grid,c.muted,0.8), border=mixc_(c.bg,c.muted,0.45);
    size_t pos=0; int kind,n; const unsigned char *pts;
    while(wm_next(world_data,world_len,&pos,&kind,&n,&pts)) {
        double plat=0,plon=0,px=0,py=0,lx=0,ly=0;     /* previous point, last point drawn to */
        for(int i=0;i<n;i++) {
            double lat,lon,x,y; wm_point(pts,i,&lat,&lon);
            wm_project(map_world,la0,lo0,lat,lon,&x,&y);
            double sx=map_sx(x), sy=map_sy(y);
            /* not drawn: the data's artificial edges (date line, south pole) and jumps across the edge of the map */
            int gap=i==0 || (fabs(plon)>179.99&&fabs(lon)>179.99) || (plat<-89.9&&lat<-89.9) || hypot(x-px,y-py)>1.5;
            if(gap) { lx=sx; ly=sy; }
            else if(i==n-1 || fabs(sx-lx)+fabs(sy-ly)>=2) { map_seg(lx,ly,sx,sy,kind?border:coast); lx=sx; ly=sy; }
            plat=lat; plon=lon; px=x; py=y;
        }
    }
}
static void map_rings(void) {
    static const int steps[6]={250,500,1000,2000,2500,5000};
    double vis=map_vh()/2/map_z*EARTH_KM; int step=steps[5];
    for(int i=0;i<6;i++) if(steps[i]>=vis/3) { step=steps[i]; break; }
    unsigned long col=mixc_(c.bg,c.acc,0.28);
    for(int km=step;km<20000;km+=step) {
        double r=km/EARTH_KM*map_z, ox_=map_sx(0), oy_=map_sy(0);
        for(int a=0;a<180;a++) { double a0=a*M_PI/90, a1=(a+1)*M_PI/90; map_seg(ox_+r*sin(a0),oy_-r*cos(a0),ox_+r*sin(a1),oy_-r*cos(a1),col); }
        if(oy_-r>MAP_TOP+14&&oy_-r<MAP_TOP+map_vh()&&ox_>0&&ox_<width-60) { char t[16]; snprintf(t,sizeof t,"%d km",km); txt((int)ox_+4,(int)(oy_-r)-3,t,mixc_(c.bg,c.acc,0.7)); }
    }
}
/* one entry per receiver with a usable locator; the hits are sorted newest first */
static void map_collect(double la0,double lo0,int home) {
    map_ns=0; map_noloc=0;
    pthread_mutex_lock(&pk_mu);
    for(int i=0;i<pk_nh;i++) {
        const pskrep_hit *h=&pk_hits[i]; int seen=0;
        for(int j=0;j<i&&!seen;j++) seen=!strcmp(pk_hits[j].receiver,h->receiver);
        if(seen) continue;
        double la,lo; if(!pskrep_loc_ll(h->locator,&la,&lo)) { map_noloc++; continue; }
        MapSt *m=&map_st[map_ns++]; m->h=*h;
        wm_project(map_world,la0,lo0,la,lo,&m->x,&m->y);
        m->km=home?pskrep_dist_km(la0,lo0,la,lo):-1; m->brg=home?wm_bearing(la0,lo0,la,lo):-1;
    }
    pthread_mutex_unlock(&pk_mu);
}
static void map_fit(int home) {
    if(!home&&!map_ns) { map_cx=0; map_cy=0; map_z=fmin(map_vw()/(2*M_PI),map_vh()/M_PI); return; }
    double x0=0,x1=0,y0=0,y1=0;
    if(!home) { x0=x1=map_st[0].x; y0=y1=map_st[0].y; }
    for(int i=0;i<map_ns;i++) { x0=fmin(x0,map_st[i].x); x1=fmax(x1,map_st[i].x); y0=fmin(y0,map_st[i].y); y1=fmax(y1,map_st[i].y); }
    double wdt=fmax(x1-x0,0.45), hgt=fmax(y1-y0,0.45);      /* at least ~2900 km across */
    map_cx=(x0+x1)/2; map_cy=(y0+y1)/2;
    map_z=fmin(map_vw()/(wdt*1.2),map_vh()/(hgt*1.2));
}
static unsigned long map_col(const pskrep_hit *h) { return !h->has_snr?c.muted:h->snr>=0?c.green:h->snr>=-10?c.yellow:c.red; }
static void draw_map(void) {
    double la0=0,lo0=0; int home=pskrep_loc_ll(my_loc,&la0,&lo0);
    if(!home) map_world=1;
    map_collect(la0,lo0,home);
    if(!map_touched) map_fit(home);
    fill(0,0,width,height,c.bg);
    map_coast(la0,lo0);
    if(!map_world) map_rings();
    if(home) { int x=(int)lrint(map_sx(0)), y=(int)lrint(map_sy(0));
        if(x>0&&x<width&&y>MAP_TOP&&y<height-MAP_BOT) { fill(x-6,y-1,13,3,c.acc); fill(x-1,y-6,3,13,c.acc); txt(x+9,y+14,my_call,c.acc); } }
    static int box[PK_MAX][3]; int nb=0;
    for(int i=0;i<map_ns;i++) {
        MapSt *m=&map_st[i]; double sx=map_sx(m->x), sy=map_sy(m->y);
        m->sx=m->sy=-100;
        if(sx<0||sx>=width||sy<MAP_TOP||sy>=height-MAP_BOT) continue;
        m->sx=(int)lrint(sx); m->sy=(int)lrint(sy);
        rfill(m->sx-4,m->sy-4,9,9,4,map_col(&m->h));
        int lx=m->sx+7, ly=m->sy+4, w=tw(m->h.receiver), clash=0;           /* newest stations get their label first */
        for(int k=0;k<nb&&!clash;k++) clash=lx<box[k][0]+box[k][2]&&box[k][0]<lx+w&&abs(ly-box[k][1])<12;
        if(!clash) { txt(lx,ly,m->h.receiver,c.text); box[nb][0]=lx; box[nb][1]=ly; box[nb][2]=w; nb++; }
    }
    map_hover=map_mx>=0?map_near(map_mx,map_my):-1;
    if(map_hover>=0) {
        const MapSt *m=&map_st[map_hover]; char l[4][64]; struct tm g; time_t tt=m->h.t; gmtime_r(&tt,&g);
        snprintf(l[0],64,"%.20s  %.8s",m->h.receiver,m->h.locator);
        if(m->km>=0) snprintf(l[1],64,"%.0f km, bearing %.0f",m->km,m->brg); else snprintf(l[1],64,"distance unknown");
        if(m->h.has_snr) snprintf(l[2],64,"SNR %+d dB  %.1f kHz",m->h.snr,m->h.freq_hz/1000.0); else snprintf(l[2],64,"%.1f kHz",m->h.freq_hz/1000.0);
        snprintf(l[3],64,"%02d:%02d UTC",g.tm_hour,g.tm_min);
        int w=0; for(int k=0;k<4;k++) if(tw(l[k])>w) w=tw(l[k]);
        w+=20; int bx=m->sx+12, by=m->sy+10;
        if(bx+w>width) bx=m->sx-12-w;
        if(by+78>height-MAP_BOT) by=m->sy-88;
        panel(bx,by,w,78,c.panel2,c.acc);
        for(int k=0;k<4;k++) txt(bx+10,by+18+k*17,l[k],k?c.text:c.acc);
    }
    fill(0,0,width,MAP_TOP,c.panel2); line(0,MAP_TOP,width,MAP_TOP,c.grid);
    txt(16,25,"Who heard me",c.acc);
    button(130,8,90,26,"Refresh",0);
    { char rb[24]; snprintf(rb,sizeof rb,"last %d min",pk_mins[pk_range]); button(230,8,110,26,rb,0); }
    button(350,8,120,26,map_world?"Azimuthal":"World map",0);
    button(480,8,60,26,"Fit",0);
    button(width-96,8,80,26,"Close",1);
    { char m[130]; pthread_mutex_lock(&pk_mu); snprintf(m,sizeof m,"%.110s",pk_msg); pthread_mutex_unlock(&pk_mu);
      { size_t ml=strlen(m); while(ml>3 && tw(m)>width-552-106) m[--ml]=0; }
      txt(552,25,m,atomic_load(&pk_busy)?c.yellow:c.muted); }
    fill(0,height-MAP_BOT,width,MAP_BOT,c.shade); line(0,height-MAP_BOT,width,height-MAP_BOT,c.grid);
    { int y=height-8, x=16;
      static const char *lg[3]={"SNR 0 dB or better","-10 .. -1","below -10"};
      unsigned long col[3]={c.green,c.yellow,c.red};
      for(int k=0;k<3;k++) { rfill(x,y-9,9,9,4,col[k]); txt(x+14,y,lg[k],c.muted); x+=14+tw(lg[k])+18; }
      char st[120];
      if(!home) snprintf(st,sizeof st,"Enter your locator in the PSK Reporter window");
      else if(map_noloc) snprintf(st,sizeof st,"%d station(s), %d without locator",map_ns,map_noloc);
      else snprintf(st,sizeof st,"%d station(s)",map_ns);
      txt(x+10,y,st,home?c.text:c.amber); x+=10+tw(st)+24;
      const char *hint="Wheel: zoom  Drag: move  Esc: close";
      if(x+tw(hint)<width-10) txt(width-10-tw(hint),y,hint,c.muted); }
}
static void map_redraw(void) { begin_buf(0,0,width,height); draw_map(); end_buf(); XFlush(dpy); map_dirty=0; }
static void map_open(void) { map_on=1; map_touched=0; map_world=0; map_drag=0; map_mx=map_my=-1; }
static void map_close(void) { map_on=0; map_drag=0; draw(); }
static void map_zoom_at(int x,int y,double f) {
    double z=map_z*f, zmin=fmin(map_vw(),map_vh())/(4*M_PI), zmax=40000;
    if(z<zmin) z=zmin;
    if(z>zmax) z=zmax;
    double px=map_cx+(x-map_vw()/2)/map_z, py=map_cy-(y-(MAP_TOP+map_vh()/2))/map_z;   /* the point under the pointer stays */
    map_cx=px-(x-map_vw()/2)/z; map_cy=py+(y-(MAP_TOP+map_vh()/2))/z;
    map_z=z; map_touched=1;
}
static void map_press(int x,int y,int btn) {
    if(y<MAP_TOP||y>=height-MAP_BOT) {
        if(btn!=1) return;
        if(rig_hit(x,y,width-96,8,80,26)) { map_close(); return; }
        if(rig_hit(x,y,130,8,90,26)) pk_refresh();
        else if(rig_hit(x,y,230,8,110,26)) pk_range=(pk_range+1)%4;
        else if(rig_hit(x,y,350,8,120,26)) { map_world=!map_world; map_touched=0; }
        else if(rig_hit(x,y,480,8,60,26)) map_touched=0;
    }
    else if(btn==4) map_zoom_at(x,y,1.25);
    else if(btn==5) map_zoom_at(x,y,0.8);
    else if(btn==1) { map_drag=1; map_px=x; map_py=y; return; }
    map_redraw();
}
static void map_motion(int x,int y) {
    map_mx=x; map_my=y;
    if(map_drag) { if(x==map_px&&y==map_py) return; map_cx-=(x-map_px)/map_z; map_cy+=(y-map_py)/map_z; map_px=x; map_py=y; map_touched=1; }
    else if(map_near(x,y)==map_hover) return;      /* nothing on screen changes */
    map_dirty=1;                                   /* drawn once per loop pass, however many motion events came */
}
/* Redraw after a key/click/refresh: while the dialog stays open only its own rectangle is repainted, buffered
   off-screen and copied in one go (no flicker, the rest of the window is untouched). Closing needs the full redraw. */
static void pk_redraw(void) {
    if(!pk_dlg) { draw(); return; }
    if(map_on) { map_redraw(); return; }
    begin_buf((width-DLG_W)/2,DLG_Y,DLG_W,PK_H);
    draw_pk_dialog();
    end_buf();
    XFlush(dpy);
}
static void pk_dlg_click(int bx,int by,int btn) {
    int rx=bx-(width-DLG_W)/2, ry=by-DLG_Y;
    if(btn!=1) return;
    if(rig_hit(rx,ry,20,44,170,28)) { pskr_on=!pskr_on; pskr_apply(); rig_cfg_save(); }
    else if(rig_hit(rx,ry,DLG_W-100,44,80,28)) pk_dlg_close();
    else if(rig_hit(rx,ry,90,84,100,28)) { pk_focus=0; ed_click(my_loc,rx-90,100); }
    else if(rig_hit(rx,ry,270,84,350,28)) { pk_focus=1; ed_click(my_ant,rx-270,350); }
    else if(rig_hit(rx,ry,90,124,250,28)) { pk_focus=2; ed_click(pk_contact,rx-90,250); }
    else if(rig_hit(rx,ry,430,124,110,28)) { pk_focus=3; ed_click(pk_dial,rx-430,110); }
    else if(rig_hit(rx,ry,130,196,90,26)) pk_refresh();
    else if(rig_hit(rx,ry,230,196,110,26)) pk_range=(pk_range+1)%4;
    else if(rig_hit(rx,ry,DLG_W-100,228,80,24)) map_open();
}
static void pk_dlg_key(KeySym ks,const char *kb,int kl) {
    if(ks==XK_Escape) { pk_dlg_close(); return; }
    if(ks==XK_Return||ks==XK_KP_Enter) { if(pk_focus<=3) { pskr_apply(); } return; }
    if(ks==XK_Tab) { pk_focus=(pk_focus+1)%4; ed_reset(); return; }
    size_t mx; char *f=pk_field(&mx); int chg=0;
    if(ed_key(f,ks,&chg)) { if(chg) pskr_apply(); return; }
    for(int i=0;i<kl;i++) { char ch=kb[i]; if(ch>=32&&ch<=126) ed_put(f,pk_focus==0?7:mx,ch); }
    pskr_apply();
}
/* SNR estimate (2500 Hz reference) of a carrier from the averaged spectrum */
static int chan_snr_db(double f) {
    double bh=sc_binhz(); int k=(int)lrint(f/bh), lo=(int)(SC_LO_HZ/bh), hi=(int)(SC_HI_HZ/bh);
    if(!sc_have||k-SC_HB<0||k+SC_HB>FFT_N/2||hi<=lo) return 0;
    static double tmp[FFT_N/2+1]; int n=0;
    for(int b=lo;b<=hi;b++) { double sum=0; for(int j=b-SC_HB;j<=b+SC_HB;j++) sum+=sc_avg[j]; tmp[n++]=sum; }
    qsort(tmp,(size_t)n,sizeof(double),sc_cmp);
    double noise_bin=tmp[n/4]*1.4/(double)(2*SC_HB+1);
    double sig=0; for(int j=k-SC_HB;j<=k+SC_HB;j++) sig+=sc_avg[j];
    sig-=noise_bin*(double)(2*SC_HB+1);
    if(noise_bin<=0||sig<=0) return -20;
    double snr=10.0*log10(sig/(noise_bin*(2500.0/bh)));
    if(snr<-30) snr=-30;
    if(snr>30) snr=30;
    return (int)lrint(snr);
}
static double pr_dial_hz=0, pr_dial_t=0;
static struct { char call[24]; int n; double t; } pr_pend[16];
static void pskr_note_call(const char *call,double audio_hz) {
    double now=mono_now(); int k=-1;
    for(int i=0;i<16;i++) if(pr_pend[i].n&&now-pr_pend[i].t>300) pr_pend[i].n=0;
    for(int i=0;i<16;i++) if(pr_pend[i].n&&!strcmp(pr_pend[i].call,call)) { k=i; break; }
    if(k<0) { for(int i=0;i<16;i++) if(!pr_pend[i].n) { k=i; break; } if(k<0) k=0; snprintf(pr_pend[k].call,sizeof pr_pend[k].call,"%s",call); pr_pend[k].n=0; }
    pr_pend[k].n++; pr_pend[k].t=now;
    if(pr_pend[k].n<2) return;                                   /* a call must be decoded twice (e.g. "CQ de X X") before it is reported: protects against misdecoded garbage */
    double dial=rig_enabled?pr_dial_hz:atof(pk_dial)*1e6;
    if(dial<1e5) return;
    pskrep_spot_add(pskr,call,dial+audio_hz,chan_snr_db(audio_hz),"PSK31");
}
/* looks at the newly decoded text of every open channel: "... de CALL" */
static void pskr_scan(void) {
    if(!pskr||!pskr_on||atomic_load(&rx_mode)!=0||tx_active()||!pskrep_loc_valid(my_loc)) return;
    double now=mono_now();
    if(rig_enabled&&now-pr_dial_t>15.0) {
        pr_dial_t=now;
        char b[128]; pthread_mutex_lock(&rig_mutex); int n=rig_xfer("f\n",b,sizeof b); pthread_mutex_unlock(&rig_mutex);
        if(n>0&&strncmp(b,"RPRT",4)!=0) { double hz=atof(b); if(hz>1e5) pr_dial_hz=hz; }
    }
    for(int i=0;i<NCH;i++) {
        Chan *c=&chans[i]; if(!c->used) continue;
        char t[1100]; int n;
        pthread_mutex_lock(&decode_text_mutex);
        { unsigned long avail=c->total-c->rep_from; n=c->len; if((unsigned long)n>avail) n=(int)avail; memcpy(t,c->buf+c->len-n,(size_t)n); t[n]=0; }
        pthread_mutex_unlock(&decode_text_mutex);
        if(n<4) continue;
        int cut=n; while(cut>0&&!isspace((unsigned char)t[cut-1])) cut--;          /* only complete words */
        if(cut<=0) continue;
        int consumed=cut;                                                          /* a trailing "de" waits for its callsign */
        { int e=cut; while(e>0&&isspace((unsigned char)t[e-1])) e--; int b=e; while(b>0&&!isspace((unsigned char)t[b-1])) b--;
          if(e-b==2&&toupper((unsigned char)t[b])=='D'&&toupper((unsigned char)t[b+1])=='E') consumed=b; }
        t[cut]=0;
        char *w[200]; int nw=0; char *save=NULL;
        for(char *tok=strtok_r(t," \t\r\n",&save);tok&&nw<200;tok=strtok_r(NULL," \t\r\n",&save)) {
            size_t L=strlen(tok); while(L&&strchr(",.;:!?",tok[L-1])) tok[--L]=0;
            for(char *p=tok;*p;p++) *p=(char)toupper((unsigned char)*p);
            if(L) w[nw++]=tok;
        }
        double af=(double)atomic_load(&c->freq_mhz)/1000.0;
        for(int k=0;k+1<nw;k++) {
            if(!strcmp(w[k],"DE")&&is_callsign(w[k+1])&&strcmp(w[k+1],my_call)) { pskr_note_call(w[k+1],af); if(k+2<nw&&!strcmp(w[k+2],w[k+1])) pskr_note_call(w[k+1],af); }
        }
        pthread_mutex_lock(&decode_text_mutex);
        { unsigned long end=c->total-(unsigned long)(n-consumed); if(end>c->rep_from) c->rep_from=end; }
        pthread_mutex_unlock(&decode_text_mutex);
    }
}
static void clear_rx_text(void) { rx_clear_all(); pthread_mutex_lock(&decode_text_mutex); snprintf(decode_text,sizeof decode_text,"Waiting for signal..."); pthread_mutex_unlock(&decode_text_mutex); }
static void clear_tx_text(void) {
    pthread_mutex_lock(&enc_mutex);
    if(atomic_load(&rx_mode)) { if(dx_enc) pskdx_enc_clear(dx_enc); dx_hold_n=0; }
    else if(tx_enc) psk31_enc_clear(tx_enc);            /* drops the not yet sent text */
    pthread_mutex_unlock(&enc_mutex);
    tx_view_start=tx_typed; tx_set_msg("");
}
/* ---------- QSO log (ADIF) ---------- */
#define DLG_LH 420
static const char *band_of(double mhz) {
    static const struct { double lo,hi; const char *n; } t[]={
        {1.8,2.0,"160m"},{3.5,4.0,"80m"},{5.25,5.45,"60m"},{7.0,7.3,"40m"},{10.1,10.15,"30m"},{14.0,14.35,"20m"},
        {18.068,18.168,"17m"},{21.0,21.45,"15m"},{24.89,24.99,"12m"},{28.0,29.7,"10m"},{50.0,54.0,"6m"},{144.0,148.0,"2m"},{430.0,440.0,"70cm"}};
    for(size_t i=0;i<sizeof t/sizeof t[0];i++) if(mhz>=t[i].lo&&mhz<=t[i].hi) return t[i].n;
    return "";
}
static char *log_field_ptr(int idx,size_t *mx) {
    switch(idx) {
        case 0: *mx=sizeof his_call; return his_call;
        case 1: *mx=sizeof lg_name; return lg_name;
        case 2: *mx=sizeof lg_qth; return lg_qth;
        case 3: *mx=sizeof lg_rs; return lg_rs;
        case 4: *mx=sizeof lg_rr; return lg_rr;
        default: *mx=sizeof lg_freq; return lg_freq;
    }
}
static void log_say(const char *m,int ok) { snprintf(log_msg,sizeof log_msg,"%.95s",m); log_msg_ok=ok; log_msg_until=time(NULL)+6; }

/* SNAP: save the current waterfall picture as a 24-bit BMP in the home folder. */
static void snap_save(void) {
    if(!waterfall||wf_width<1||wf_height<1) { log_say("Snapshot: no waterfall yet",0); return; }
    int w=wf_width,h=wf_height; const char *home=HOME_DIR();
    time_t t=time(NULL); struct tm lt; localtime_r(&t,&lt);
    char path[600]; snprintf(path,sizeof path,"%s/digipan_snap_%04d%02d%02d_%02d%02d%02d.bmp",home&&*home?home:".",
        lt.tm_year+1900,lt.tm_mon+1,lt.tm_mday,lt.tm_hour,lt.tm_min,lt.tm_sec);
    FILE *f=fopen(path,"wb"); if(!f) { log_say("Snapshot: cannot write file",0); return; }
    unsigned rowb=((unsigned)w*3+3u)&~3u, dsz=rowb*(unsigned)h, fsz=54+dsz;
    unsigned char hd[54]={0}; hd[0]='B'; hd[1]='M';
    #define LE32(o,v) do{hd[o]=(unsigned char)(v);hd[o+1]=(unsigned char)((v)>>8);hd[o+2]=(unsigned char)((v)>>16);hd[o+3]=(unsigned char)((v)>>24);}while(0)
    LE32(2,fsz); LE32(10,54u); LE32(14,40u); LE32(18,(unsigned)w); LE32(22,(unsigned)h);
    hd[26]=1; hd[28]=24; LE32(34,dsz); LE32(38,2835u); LE32(42,2835u);
    fwrite(hd,1,54,f);
    unsigned char *row=(unsigned char*)calloc(1,rowb); int ok=row!=NULL;
    for(int y=h-1;ok&&y>=0;y--) {
        for(int x=0;x<w;x++) { unsigned long pv=wf_palette[waterfall[(size_t)y*(size_t)w+(size_t)x]];
            row[x*3]=(unsigned char)pv; row[x*3+1]=(unsigned char)(pv>>8); row[x*3+2]=(unsigned char)(pv>>16); }
        if(fwrite(row,1,rowb,f)!=rowb) ok=0;
    }
    free(row); if(fclose(f)!=0) ok=0;
    const char *bn=strrchr(path,'/'); bn=bn?bn+1:path; char m[160]; snprintf(m,sizeof m,ok?"Saved: %s":"Snapshot failed: %s",bn); log_say(m,ok);
}
static void log_add(const Qso *q) {
    if(nqso==qcap) { int nc=qcap?qcap*2:256; Qso *nq=realloc(qsos,(size_t)nc*sizeof *nq); if(!nq) return; qsos=nq; qcap=nc; }
    qsos[nqso++]=*q;
}
static void cpy(char *d,size_t n,const char *s,size_t len) { if(len>=n) len=n-1; memcpy(d,s,len); d[len]=0; }
static void adif_parse(const char *buf,size_t len) {
    size_t i=0, rec=0; Qso q; memset(&q,0,sizeof q);
    while(i<len) {
        if(buf[i]!='<') { i++; continue; }
        size_t j=i+1; while(j<len&&buf[j]!='>') j++;
        if(j>=len) break;
        char tag[48]; cpy(tag,sizeof tag,buf+i+1,j-i-1);
        char *colon=strchr(tag,':'); size_t fl=0;
        if(colon) { *colon=0; fl=(size_t)atoi(colon+1); }
        for(char *p=tag;*p;p++) *p=(char)toupper((unsigned char)*p);
        i=j+1;
        if(!strcmp(tag,"EOH")) { rec=i; memset(&q,0,sizeof q); continue; }
        if(!strcmp(tag,"EOR")) {
            if(q.call[0]) {
                size_t s=rec; while(s<i&&(buf[s]=='\n'||buf[s]=='\r'||buf[s]==' ')) s++;
                q.raw=malloc(i-s+2); if(q.raw) { memcpy(q.raw,buf+s,i-s); q.raw[i-s]=0; log_add(&q); }
            }
            memset(&q,0,sizeof q); rec=i; continue;
        }
        if(fl>0&&i+fl<=len) {
            const char *v=buf+i;
            if(!strcmp(tag,"CALL")) cpy(q.call,sizeof q.call,v,fl);
            else if(!strcmp(tag,"QSO_DATE")) cpy(q.date,sizeof q.date,v,fl);
            else if(!strcmp(tag,"TIME_ON")) cpy(q.time_on,sizeof q.time_on,v,fl);
            else if(!strcmp(tag,"BAND")) cpy(q.band,sizeof q.band,v,fl);
            else if(!strcmp(tag,"MODE")) cpy(q.mode,sizeof q.mode,v,fl);
            else if(!strcmp(tag,"NAME")) cpy(q.name,sizeof q.name,v,fl);
            else if(!strcmp(tag,"QTH")) cpy(q.qth,sizeof q.qth,v,fl);
            else if(!strcmp(tag,"RST_SENT")) cpy(q.rst_s,sizeof q.rst_s,v,fl);
            else if(!strcmp(tag,"RST_RCVD")) cpy(q.rst_r,sizeof q.rst_r,v,fl);
            else if(!strcmp(tag,"FREQ")) { char t[24]; cpy(t,sizeof t,v,fl); q.freq=atof(t); }
            i+=fl;
        }
    }
}
static void log_open(void) {
    log_auto[4]=2;
    if(!log_path[0]) { const char *h=HOME_DIR(); snprintf(log_path,sizeof log_path,"%s/digipan_log.adi",h&&*h?h:"."); }
    FILE *f=fopen(log_path,"rb"); if(!f) return;
    fseek(f,0,SEEK_END); long sz=ftell(f); fseek(f,0,SEEK_SET);
    if(sz>0&&sz<64L*1024*1024) { char *b=malloc((size_t)sz+1); if(b) { size_t n=fread(b,1,(size_t)sz,f); adif_parse(b,n); free(b); } }
    fclose(f);
}
static void adif_header(FILE *f) { fprintf(f,"DigiPan Next ADIF log\n<ADIF_VER:5>3.1.4 <PROGRAMID:10>DigiPanNext <PROGRAMVERSION:%d>%s <EOH>\n\n",(int)strlen(DP_VERSION),DP_VERSION); }
static int log_rewrite(void) {
    char tmp[320]; snprintf(tmp,sizeof tmp,"%s.tmp",log_path);
    FILE *f=fopen(tmp,"w"); if(!f) return -1;
    adif_header(f);
    for(int i=0;i<nqso;i++) { fputs(qsos[i].raw,f); fputc('\n',f); }
    int ok=(fflush(f)==0&&fsync(fileno(f))==0); fclose(f);
#ifdef _WIN32
    if(!ok||!MoveFileExA(tmp,log_path,MOVEFILE_REPLACE_EXISTING)) return -1;
#else
    if(!ok||rename(tmp,log_path)!=0) return -1;
#endif
    return 0;
}
static int adif_put(char *buf,size_t n,int off,const char *tag,const char *val) {
    if(!val||!*val) return off;
    int w=snprintf(buf+off,n-(size_t)off,"<%s:%zu>%s ",tag,strlen(val),val);
    return (w<0||(size_t)w>=n-(size_t)off)?off:off+w;
}
static void log_poll_freq(void) {
    if(!rig_enabled||tx_active()) return;
    char b[128]; pthread_mutex_lock(&rig_mutex); int n=rig_xfer("f\n",b,sizeof b); pthread_mutex_unlock(&rig_mutex);
    if(n>0&&strncmp(b,"RPRT",4)!=0) { double hz=atof(b); if(hz>1e5) { snprintf(lg_freq,sizeof lg_freq,"%.5f",hz/1e6+tuned/1e6); log_auto[5]=1; } }
}
static void log_check_dupe(void);
/* Nothing heard or filled in before a band change may get the new frequency. A field typed by the operator stays. */
static void band_forget(void) {
    memset(pr_pend,0,sizeof pr_pend);
    pthread_mutex_lock(&decode_text_mutex); for(int i=0;i<NCH;i++) chans[i].rep_from=chans[i].scan_from=chans[i].total; pthread_mutex_unlock(&decode_text_mutex);
    log_channel_changed();
}
/* A row of the Band menu: tune the radio (CAT) and let the log and PSK Reporter use the new dial frequency.
   The messages go to the TX line: the one in the log bar does not show in a narrow window. */
static void band_select(int row) {
    if(tx_active()) { tx_set_msg("Stop TX before changing the band"); return; }
    if(atomic_load(&rig_busy)) { tx_set_msg("Wait for the radio setup to finish"); return; }   /* Test PTT keys the radio */
    long hz=bands[row].hz;
    if(rig_enabled) {
        char cmd[32]; snprintf(cmd,sizeof cmd,"F %ld\n",hz);
        int rc=rig_cmd(cmd);
        if(rc==-2) { tx_set_msg("Rig: frequency not accepted"); return; }
        if(rc) {                                   /* no answer: the radio may have moved, so read it again before any report */
            band_forget(); pr_dial_hz=0; pr_dial_t=0; if(log_auto[5]) lg_freq[0]=0; log_check_dupe();
            tx_set_msg("Rig: no answer - check the frequency"); return;
        }
    }
    snprintf(pk_dial,sizeof pk_dial,"%.3f",(double)hz/1e6); rig_cfg_save();
    snprintf(lg_freq,sizeof lg_freq,"%.5f",(double)hz/1e6+tuned/1e6); log_auto[5]=1;
    pr_dial_hz=(double)hz; pr_dial_t=mono_now();
    band_forget(); log_check_dupe();
    char m[96];
    if(rig_enabled) snprintf(m,sizeof m,"%s: %.3f MHz",bands[row].name,(double)hz/1e6);
    else snprintf(m,sizeof m,"No CAT: tune the radio to %.3f MHz",(double)hz/1e6);
    tx_set_msg(m);
}
static void log_reset_fields(void) {
    his_call[0]=lg_name[0]=lg_qth[0]=0; snprintf(lg_rs,sizeof lg_rs,"599"); snprintf(lg_rr,sizeof lg_rr,"599");
    for(int i=0;i<5;i++) log_auto[i]=0;
    log_auto[4]=2;                                   /* default 599: may be replaced by a decoded report */
    qso_start=0; log_dupe[0]=0; log_dupe_hard=0;
    pthread_mutex_lock(&decode_text_mutex); for(int i=0;i<NCH;i++) chans[i].scan_from=chans[i].total; pthread_mutex_unlock(&decode_text_mutex);
}
static void log_do(void) {
    if(!his_call[0]) { log_say("Enter the other station's callsign first",0); return; }
    time_t now=time(NULL); if(!qso_start) qso_start=now;
    if(log_auto[5]) log_poll_freq();
    double mhz=atof(lg_freq);
    Qso q; memset(&q,0,sizeof q);
    struct tm a,b; gmtime_r(&qso_start,&a); gmtime_r(&now,&b);
    char d1[9],t1[7],d2[9],t2[7],fr[24];
    strftime(d1,sizeof d1,"%Y%m%d",&a); strftime(t1,sizeof t1,"%H%M%S",&a);
    strftime(d2,sizeof d2,"%Y%m%d",&b); strftime(t2,sizeof t2,"%H%M%S",&b);
    const char *band=band_of(mhz);
    snprintf(q.call,sizeof q.call,"%s",his_call); snprintf(q.date,sizeof q.date,"%s",d1); snprintf(q.time_on,sizeof q.time_on,"%s",t1);
    snprintf(q.band,sizeof q.band,"%s",band); snprintf(q.mode,sizeof q.mode,"PSK"); snprintf(q.name,sizeof q.name,"%s",lg_name);
    snprintf(q.qth,sizeof q.qth,"%s",lg_qth); snprintf(q.rst_s,sizeof q.rst_s,"%s",lg_rs); snprintf(q.rst_r,sizeof q.rst_r,"%s",lg_rr); q.freq=mhz;
    char raw[1024]; int o=0;
    o=adif_put(raw,sizeof raw,o,"CALL",q.call); o=adif_put(raw,sizeof raw,o,"QSO_DATE",d1); o=adif_put(raw,sizeof raw,o,"TIME_ON",t1);
    o=adif_put(raw,sizeof raw,o,"QSO_DATE_OFF",d2); o=adif_put(raw,sizeof raw,o,"TIME_OFF",t2);
    o=adif_put(raw,sizeof raw,o,"BAND",band);
    if(mhz>0) { snprintf(fr,sizeof fr,"%.6f",mhz); o=adif_put(raw,sizeof raw,o,"FREQ",fr); }
    o=adif_put(raw,sizeof raw,o,"MODE","PSK");
    if(atomic_load(&rx_mode)) o=adif_put(raw,sizeof raw,o,"APP_DIGIPAN_MODE",mode_name(atomic_load(&rx_mode))); else o=adif_put(raw,sizeof raw,o,"SUBMODE","BPSK31");
    o=adif_put(raw,sizeof raw,o,"RST_SENT",q.rst_s); o=adif_put(raw,sizeof raw,o,"RST_RCVD",q.rst_r);
    o=adif_put(raw,sizeof raw,o,"NAME",q.name); o=adif_put(raw,sizeof raw,o,"QTH",q.qth);
    o=adif_put(raw,sizeof raw,o,"STATION_CALLSIGN",my_call); o=adif_put(raw,sizeof raw,o,"OPERATOR",my_call);
    if(o+8<(int)sizeof raw) snprintf(raw+o,sizeof raw-(size_t)o,"<EOR>");
    FILE *f=fopen(log_path,"a");
    if(!f) { log_say("Cannot write the log file",0); return; }
    fseek(f,0,SEEK_END); if(ftell(f)==0) adif_header(f);
    int ok=(fprintf(f,"%s\n",raw)>0&&fflush(f)==0&&fsync(fileno(f))==0); fclose(f);
    if(!ok) { log_say("Write error - QSO NOT saved",0); return; }
    q.raw=strdup(raw); if(q.raw) log_add(&q);
    char m[96]; snprintf(m,sizeof m,"Logged %s %s %s",q.call,band,mhz>0?"":"(no frequency)"); log_say(m,1);
    log_reset_fields();
}
static void log_check_dupe(void) {
    log_dupe[0]=0; log_dupe_hard=0;
    if(!his_call[0]) return;
    const char *cb=band_of(atof(lg_freq));
    for(int i=nqso-1;i>=0;i--) {
        if(strcasecmp(qsos[i].call,his_call)) continue;
        if(cb[0]&&!strcmp(cb,qsos[i].band)) { snprintf(log_dupe,sizeof log_dupe,"DUPE: %s %s %.8s",qsos[i].call,qsos[i].band,qsos[i].date); log_dupe_hard=1; return; }
        if(!log_dupe[0]) snprintf(log_dupe,sizeof log_dupe,"Worked before: %s %.8s",qsos[i].band[0]?qsos[i].band:"?",qsos[i].date);
    }
}
static int is_callsign(const char *w) {
    size_t n=strlen(w); const char *sl=strchr(w,'/'); size_t m=sl?(size_t)(sl-w):n;
    if(m<3||m>7) return 0;
    if(!isalpha((unsigned char)w[m-1])) return 0;
    int dig=0; for(size_t i=1;i<m&&i<=3;i++) if(isdigit((unsigned char)w[i])) dig=1;
    if(!dig) return 0;
    for(size_t i=0;i<n;i++) if(!isalnum((unsigned char)w[i])&&w[i]!='/') return 0;
    return 1;
}
static int is_alpha_word(const char *w,size_t lo,size_t hi) {
    size_t n=strlen(w); if(n<lo||n>hi) return 0;
    for(size_t i=0;i<n;i++) if(!isalpha((unsigned char)w[i])) return 0;
    static const char *stop[]={"QTH","NAME","RST","UR","DE","AGN","PSE","PLS","HW","TNX","TKS","FER","FOR","THE","AND","BTU","CQ","IS","HR","IN","OP","ES","MY","SK","QRZ","K"};
    for(size_t i=0;i<sizeof stop/sizeof stop[0];i++) if(!strcmp(w,stop[i])) return 0;
    return 1;
}
static void set_auto(int idx,const char *v) {
    size_t mx; char *f=log_field_ptr(idx,&mx);
    if(!v[0]||(f[0]&&!log_auto[idx])) return;          /* never overwrite what the operator typed */
    if(!strcmp(f,v)) return;
    snprintf(f,mx,"%s",v); log_auto[idx]=1;
}
/* Looks at the text decoded since the last QSO and fills empty fields with guesses (yellow). */
static int log_scan(void) {
    char t[1100]; int n;
    pthread_mutex_lock(&decode_text_mutex);
    { Chan *c=&CUR; unsigned long avail=c->total-c->scan_from; n=c->len; if((unsigned long)n>avail) n=(int)avail; memcpy(t,c->buf+c->len-n,(size_t)n); t[n]=0; }
    pthread_mutex_unlock(&decode_text_mutex);
    char w[160][32]; int nw=0;
    for(int i=0;i<n&&nw<160;) {
        while(i<n&&!(isalnum((unsigned char)t[i])||t[i]=='/')) i++;
        int k=0; while(i<n&&(isalnum((unsigned char)t[i])||t[i]=='/')) { if(k<31) w[nw][k++]=(char)toupper((unsigned char)t[i]); i++; }
        if(k) { w[nw][k]=0; nw++; }
    }
    if(n>0&&(isalnum((unsigned char)t[n-1])||t[n-1]=='/')&&nw>0) nw--;      /* last word may still be arriving */
    char cc[24]="",nm[32]="",qt[40]="",rr[8]="";
    for(int i=0;i<nw;i++) {
        if(!strcmp(w[i],"DE")&&i+1<nw&&is_callsign(w[i+1])&&strcmp(w[i+1],my_call)) snprintf(cc,sizeof cc,"%.20s",w[i+1]);
        if(!strcmp(w[i],"NAME")||!strcmp(w[i],"OP")||!strcmp(w[i],"HANDLE")) {
            int j=i+1; while(j<nw&&(!strcmp(w[j],"IS")||!strcmp(w[j],"HR")||!strcmp(w[j],"ITS"))) j++;
            if(j<nw&&is_alpha_word(w[j],2,12)) { snprintf(nm,sizeof nm,"%.20s",w[j]); for(char *p=nm+1;*p;p++) *p=(char)tolower((unsigned char)*p); }
        }
        if(!strcmp(w[i],"QTH")) {
            int j=i+1; while(j<nw&&(!strcmp(w[j],"IS")||!strcmp(w[j],"HR")||!strcmp(w[j],"IN"))) j++;
            if(j<nw&&is_alpha_word(w[j],2,20)) { snprintf(qt,sizeof qt,"%.30s",w[j]); for(char *p=qt+1;*p;p++) *p=(char)tolower((unsigned char)*p); }
        }
        if(!strcmp(w[i],"RST")||!strcmp(w[i],"UR")) {
            int j=i+1; while(j<nw&&!strcmp(w[j],"IS")) j++;
            if(j<nw&&strlen(w[j])==3&&w[j][0]>='1'&&w[j][0]<='5'&&w[j][1]>='1'&&w[j][1]<='9'&&w[j][2]>='1'&&w[j][2]<='9') snprintf(rr,sizeof rr,"%.3s",w[j]);
        }
    }
    char before[200]; snprintf(before,sizeof before,"%s|%s|%s|%s",his_call,lg_name,lg_qth,lg_rr);
    int had=his_call[0]!=0;
    if(!(log_focus==0)) set_auto(0,cc);
    if(log_focus!=1) set_auto(1,nm);
    if(log_focus!=2) set_auto(2,qt);
    if(log_focus!=4) set_auto(4,rr);
    char after[200]; snprintf(after,sizeof after,"%s|%s|%s|%s",his_call,lg_name,lg_qth,lg_rr);
    if(!had&&his_call[0]) { qso_start=time(NULL); if(!lg_freq[0]||log_auto[5]) log_poll_freq(); }
    if(strcmp(before,after)) { log_check_dupe(); return 1; }
    return 0;
}
static void log_box(int idx,int x,int y,int w,int h) {
    size_t mx; char *s=log_field_ptr(idx,&mx); int foc=(log_focus==idx);
    unsigned long col=c.text;
    if(idx==0&&log_dupe_hard) col=c.red; else if(log_auto[idx]==1&&s[0]) col=c.yellow;
    edit_box(x,y,w,h,s,foc,col);
}
#define LB_H 28
static int log_bar_y(void) { return height-102; }
static void draw_log_bar_impl(void) {
    int ly=log_bar_y(), ty=ly+LB_H/2+5;
    fill(8,ly-4,width-16,LB_H+8,c.panel);
    txt(14,ty,"Call",c.muted);   log_box(0,44,ly,104,LB_H);
    txt(156,ty,"Name",c.muted);  log_box(1,194,ly,96,LB_H);
    txt(298,ty,"QTH",c.muted);   log_box(2,328,ly,110,LB_H);
    txt(446,ty,"S",c.muted);     log_box(3,458,ly,36,LB_H);
    txt(502,ty,"R",c.muted);     log_box(4,514,ly,36,LB_H);
    txt(558,ty,"MHz",c.muted);   log_box(5,588,ly,76,LB_H);
    int room=(width-330-672)/7;
    if(room>8) {
        char info[160]; unsigned long col=c.muted;
        if(log_msg[0]&&time(NULL)<log_msg_until) { snprintf(info,sizeof info,"%s",log_msg); col=log_msg_ok?c.green:c.red; }
        else if(log_dupe[0]) { snprintf(info,sizeof info,"%s",log_dupe); col=log_dupe_hard?c.red:c.yellow; }
        else { time_t now=time(NULL); struct tm g; gmtime_r(&now,&g); snprintf(info,sizeof info,"UTC %02d:%02d:%02d  %s",g.tm_hour,g.tm_min,g.tm_sec,band_of(atof(lg_freq))); }
        char clip[160]; snprintf(clip,sizeof clip,"%.*s",room,info);
        txt(672,ty,clip,col);
    }
    button(width-322,ly,78,LB_H,atomic_load(&hq_busy)?"...":"Lookup",0);
    button(width-236,ly,84,LB_H,"Log QSO",1); button(width-142,ly,56,LB_H,"Clear",0); button(width-78,ly,64,LB_H,"List",0);
}
static void draw_log_bar(void) {
    begin_buf(8,log_bar_y()-4,width-16,LB_H+8);
    draw_log_bar_impl();
    end_buf();
}
static void log_channel_changed(void) {
    static const int idx[3]={0,1,2};
    for(int k=0;k<3;k++) { size_t mx; char *f=log_field_ptr(idx[k],&mx); if(log_auto[idx[k]]==1) { f[0]=0; log_auto[idx[k]]=0; } }
    if(log_auto[4]==1) { snprintf(lg_rr,sizeof lg_rr,"599"); log_auto[4]=2; }
    if(!his_call[0]) qso_start=0;
    log_dupe[0]=0; log_dupe_hard=0;
}
static void log_clear_form(void) { log_reset_fields(); }
static int log_bar_click(int x,int y,int btn) {
    int ly=log_bar_y(); int was=log_focus;
    int inb=(y>=ly&&y<ly+LB_H&&(btn==1||(btn==3&&x>=width-322&&x<width-244)));
    if(!inb) { if(was>=0) { log_focus=-1; draw_log_bar(); } return 0; }
    if(btn==3) { hq_click(3); return 1; }
    static const int fx[6]={44,194,328,458,514,588}, fw[6]={104,96,110,36,36,76};
    for(int i=0;i<6;i++) if(x>=fx[i]&&x<fx[i]+fw[i]) { size_t mx_; char *f_=log_field_ptr(i,&mx_); log_focus=i; ed_click(f_,x-fx[i],fw[i]); return 1; }
    log_focus=-1;
    if(x>=width-322&&x<width-244) hq_click(1);
    else if(x>=width-236&&x<width-152) log_do();
    else if(x>=width-142&&x<width-86) log_clear_form();
    else if(x>=width-78&&x<width-14) { log_dlg=1; log_sel=0; log_scroll=0; log_confirm=0; }
    return 1;
}
static void log_key(KeySym ks,const char *kb,int kl) {
    if(ks==XK_Escape) { log_focus=-1; return; }
    if(ks==XK_Tab) { log_focus=(log_focus+1)%6; ed_reset(); return; }
    if(ks==XK_Return||ks==XK_KP_Enter) { log_do(); return; }
    size_t mx; char *f=log_field_ptr(log_focus,&mx); size_t n=strlen(f);
    int chg=0; (void)n;
    if(!ed_key(f,ks,&chg)) for(int i=0;i<kl;i++) {
        char ch=kb[i]; if(ch<32||ch>126) continue;
        if(log_focus==0) { if(ch>='a'&&ch<='z') ch=(char)(ch-32); if(!((ch>='A'&&ch<='Z')||(ch>='0'&&ch<='9')||ch=='/')) continue; }
        else if(log_focus==3||log_focus==4) { if(ch<'0'||ch>'9') continue; }
        else if(log_focus==5) { if(!((ch>='0'&&ch<='9')||ch=='.')) continue; }
        else if(ch=='<'||ch=='>') continue;
        if(ed_put(f,mx,ch)) chg=1;
    }
    if(chg) {
        log_auto[log_focus]=0;
        if(log_focus==0&&his_call[0]&&!qso_start) { qso_start=time(NULL); if(!lg_freq[0]||log_auto[5]) { draw_log_bar(); XFlush(dpy); log_poll_freq(); } }
        if(log_focus==0||log_focus==5) log_check_dupe();
    }
}
/* ---------- callsign lookup (HamQTH) and "click a callsign in the received text" ---------- */
static hq_info hq_res; static int hq_rc=0; static char hq_err[100]="", hq_call[24]="", hq_msg[120]="";
static pthread_mutex_t hq_mu=PTHREAD_MUTEX_INITIALIZER;
static void *hq_thread(void *unused) {
    (void)unused;
    char call[24], user[32], pass[80]; hq_info r; char err[100]="";
    pthread_mutex_lock(&hq_mu); snprintf(call,sizeof call,"%s",hq_call); snprintf(user,sizeof user,"%s",hq_user[0]?hq_user:my_call); snprintf(pass,sizeof pass,"%s",hq_pass); pthread_mutex_unlock(&hq_mu);
    int rc=hq_lookup(user,pass,call,&r,err,sizeof err);
    pthread_mutex_lock(&hq_mu); hq_res=r; hq_rc=rc; snprintf(hq_err,sizeof hq_err,"%s",err); pthread_mutex_unlock(&hq_mu);
    atomic_store(&hq_done,1); atomic_store(&hq_busy,0);
    return NULL;
}
static void lk_open(void) { lk_dlg=1; lk_focus=hq_user[0]?1:0; ed_reset(); }
static void hq_start(const char *call) {
    if(!hq_pass[0]) { log_say("HamQTH login needed (right click Lookup)",0); lk_open(); return; }
    if(!call[0]) { log_say("Enter or click a callsign first",0); return; }
    if(atomic_exchange(&hq_busy,1)) return;
    pthread_mutex_lock(&hq_mu); snprintf(hq_call,sizeof hq_call,"%s",call); snprintf(hq_msg,sizeof hq_msg,"Looking up %.20s ...",call); pthread_mutex_unlock(&hq_mu);
    pthread_t t; if(pthread_create(&t,NULL,hq_thread,NULL)==0) pthread_detach(t); else atomic_store(&hq_busy,0);
    log_say("HamQTH: looking up ...",1);
}
static void hq_click(int btn) { if(btn==3||!hq_pass[0]) lk_open(); else hq_start(his_call); }
/* UI thread: the lookup finished. Fills Name and QTH (yellow = guessed, never over what was typed). */
static void hq_apply(void) {
    hq_info r; int rc; char err[100], call[24];
    pthread_mutex_lock(&hq_mu); r=hq_res; rc=hq_rc; snprintf(err,sizeof err,"%s",hq_err); snprintf(call,sizeof call,"%s",hq_call); pthread_mutex_unlock(&hq_mu);
    char m[256];
    if(rc==1) {
        if(!strcmp(call,his_call)) { set_auto(1,r.name); set_auto(2,r.qth); }
        char dist[24]=""; double la0,lo0,la,lo;
        if(r.grid[0]&&pskrep_loc_ll(my_loc,&la0,&lo0)&&pskrep_loc_ll(r.grid,&la,&lo)) snprintf(dist,sizeof dist,", %.0f km",pskrep_dist_km(la0,lo0,la,lo));
        snprintf(m,sizeof m,"%s - %s (%s)%s",r.name[0]?r.name:"?",r.qth[0]?r.qth:"?",r.country[0]?r.country:"?",dist);
        log_say(m,1);
    } else if(rc==0) { snprintf(m,sizeof m,"%s is not in the HamQTH callbook",call); log_say(m,0); }
    else { snprintf(m,sizeof m,"%s",err); log_say(m,0); }
    pthread_mutex_lock(&hq_mu); snprintf(hq_msg,sizeof hq_msg,"%.110s",m); pthread_mutex_unlock(&hq_mu);
}
/* A click on a callsign in the received text of channel ci (x = pixel column): it becomes the Call of the log bar. */
static int rx_click_call(int ci,int x) {
    int fit=(width-150-130)/7; if(fit<10) fit=10; if(fit>1000) fit=1000;
    char t[1030];
    pthread_mutex_lock(&decode_text_mutex);
    { Chan *c=&chans[ci]; int st=c->len>fit?c->len-fit:0; snprintf(t,sizeof t,"%s",c->buf+st); }
    pthread_mutex_unlock(&decode_text_mutex);
    int cw=ed_cw(), col=(x-150)/cw, n=(int)strlen(t);
    if(x<150||col<0||col>=n) return 0;
#define ISW(ch) (isalnum((unsigned char)(ch))||(ch)=='/')
    if(!ISW(t[col])) return 0;
    int a=col,b=col; while(a>0&&ISW(t[a-1])) a--; while(b<n&&ISW(t[b])) b++;
#undef ISW
    char w[sizeof his_call]; if(b-a<3||b-a>=(int)sizeof w) return 0;
    for(int i=0;i<b-a;i++) w[i]=(char)toupper((unsigned char)t[a+i]);
    w[b-a]=0;
    if(!is_callsign(w)) return 0;
    log_channel_changed();                             /* forget what was auto-filled for the previous station */
    snprintf(his_call,sizeof his_call,"%s",w); log_auto[0]=0; log_focus=-1; ed_reset();
    if(!qso_start) { qso_start=time(NULL); if(!lg_freq[0]||log_auto[5]) log_poll_freq(); }
    log_check_dupe();
    if(hq_auto&&hq_pass[0]) hq_start(his_call);
    return 1;
}
#define LK_H 270
static void draw_lk_dialog(void) {
    if(!lk_dlg) return;
    int dx=(width-DLG_W)/2, dy=DLG_Y;
    dlg_frame(dx,dy,DLG_W,LK_H);
    txt(dx+20,dy+26,"Callsign lookup (HamQTH)",c.text);
    txt(dx+DLG_W-250,dy+26,"Tab: next field   Esc: close",c.muted);
    txt(dx+20,dy+60,"Looks up name and QTH of the other station in the free HamQTH callbook.",c.text);
    txt(dx+20,dy+80,"You need a HamQTH account (www.hamqth.com). Use your password or an API key (hqk_...).",c.muted);
    txt(dx+20,dy+119,"User",c.text);     field_box(dx+110,dy+100,200,28,hq_user,lk_focus==0);
    txt(dx+20,dy+159,"Password",c.text); ed_mask=1; field_box(dx+110,dy+140,360,28,hq_pass,lk_focus==1); ed_mask=0;
    txt(dx+330,dy+119,hq_user[0]?"":"(empty: your callsign)",c.muted);
    toggle_btn(dx+20,dy+184,270,28,"Auto lookup on click",hq_auto);
    button(dx+300,dy+184,120,28,atomic_load(&hq_busy)?"Looking up...":"Lookup now",0);
    button(dx+430,dy+184,80,28,"Close",1);
    char m[120]; pthread_mutex_lock(&hq_mu); snprintf(m,sizeof m,"%s",hq_msg); pthread_mutex_unlock(&hq_mu);
    { size_t ml=strlen(m); while(ml>3 && tw(m)>DLG_W-40) m[--ml]=0; }
    txt(dx+20,dy+240,m[0]?m:"Click a callsign in the received text, or type it in the Call field and press Lookup.",c.muted);
    txt(dx+20,dy+258,"The password is stored in the config file (readable only by you on Linux).",c.muted);
}
static void lk_dlg_close(void) { lk_dlg=0; rig_cfg_save(); }
static void lk_dlg_click(int bx,int by,int btn) {
    int rx=bx-(width-DLG_W)/2, ry=by-DLG_Y;
    if(btn!=1) return;
    if(rig_hit(rx,ry,110,100,200,28)) { lk_focus=0; ed_click(hq_user,rx-110,200); }
    else if(rig_hit(rx,ry,110,140,360,28)) { lk_focus=1; ed_click(hq_pass,rx-110,360); }
    else if(rig_hit(rx,ry,20,184,270,28)) { hq_auto=!hq_auto; rig_cfg_save(); }
    else if(rig_hit(rx,ry,300,184,120,28)) { rig_cfg_save(); hq_start(his_call); }
    else if(rig_hit(rx,ry,430,184,80,28)) lk_dlg_close();
}
static void lk_dlg_key(KeySym ks,const char *kb,int kl) {
    if(ks==XK_Escape) { lk_dlg_close(); return; }
    if(ks==XK_Tab||ks==XK_ISO_Left_Tab) { lk_focus=!lk_focus; ed_reset(); return; }
    if(ks==XK_Return||ks==XK_KP_Enter) { rig_cfg_save(); hq_start(his_call); return; }
    char *f=lk_focus?hq_pass:hq_user; size_t mx=lk_focus?sizeof hq_pass:sizeof hq_user; int chg=0;
    if(ed_key(f,ks,&chg)) return;
    for(int i=0;i<kl;i++) {
        char ch=kb[i]; if(ch<33||ch>126) continue;
        if(!lk_focus) { if(ch>='a'&&ch<='z') ch=(char)(ch-32); if(!isalnum((unsigned char)ch)&&ch!='/') continue; }
        ed_put(f,mx,ch);
    }
}
/* ---- list dialog ---- */
#define LROWS 12
static void draw_log_dialog(void) {
    if(!log_dlg) return;
    int dx=(width-DLG_W)/2, dy=DLG_Y;
    dlg_frame(dx,dy,DLG_W,DLG_LH);
    char h[200]; snprintf(h,sizeof h,"QSO log - %d QSOs   (%.60s)",nqso,log_path); txt(dx+20,dy+26,h,c.text);
    txt(dx+20,dy+52,"Date       UTC    Call        Band  RST      Name         QTH",c.muted);
    for(int r=0;r<LROWS;r++) {
        int k=nqso-1-(log_scroll+r); if(k<0) break;
        const Qso *q=&qsos[k]; int y=dy+58+r*24;
        if(log_scroll+r==log_sel) sel_row(dx+20,y,600,23);
        char row[200], d[12]="", tm[8]="";
        if(strlen(q->date)==8) snprintf(d,sizeof d,"%.4s-%.2s-%.2s",q->date,q->date+4,q->date+6);
        if(strlen(q->time_on)>=4) snprintf(tm,sizeof tm,"%.2s:%.2s",q->time_on,q->time_on+2);
        snprintf(row,sizeof row,"%-10s %-5s  %-11.11s %-5.5s %3.3s/%-3.3s  %-12.12s %.16s",d,tm,q->call,q->band,q->rst_s,q->rst_r,q->name,q->qth);
        txt(dx+28,y+16,row,c.text);
    }
    if(nqso==0) txt(dx+28,dy+80,"(no QSOs logged yet)",c.muted);
    button(dx+20,dy+382,170,28,log_confirm?"Really delete?":"Delete selected",log_confirm);
    button(dx+200,dy+382,80,28,"Close",1);
    txt(dx+300,dy+401,"Up/Down/wheel: scroll   Esc: close",c.muted);
}
static void log_dlg_select(int d) {
    log_sel+=d; if(log_sel<0) log_sel=0; if(log_sel>=nqso) log_sel=nqso-1; if(log_sel<0) log_sel=0;
    if(log_sel<log_scroll) log_scroll=log_sel;
    if(log_sel>=log_scroll+LROWS) log_scroll=log_sel-LROWS+1;
    log_confirm=0;
}
static void log_dlg_click(int bx,int by,int btn) {
    int rx=bx-(width-DLG_W)/2, ry=by-DLG_Y;
    if(btn==4) { log_dlg_select(-1); return; }
    if(btn==5) { log_dlg_select(1); return; }
    if(btn!=1) return;
    if(rig_hit(rx,ry,20,58,600,LROWS*24)) { int i=log_scroll+(ry-58)/24; if(i<nqso) log_sel=i; log_confirm=0; }
    else if(rig_hit(rx,ry,20,382,170,28)) {
        if(nqso==0) return;
        if(!log_confirm) { log_confirm=1; return; }
        int k=nqso-1-log_sel;
        if(k>=0&&k<nqso) {
            Qso keep=qsos[k]; memmove(&qsos[k],&qsos[k+1],(size_t)(nqso-k-1)*sizeof *qsos); nqso--;
            if(log_rewrite()!=0) { memmove(&qsos[k+1],&qsos[k],(size_t)(nqso-k)*sizeof *qsos); qsos[k]=keep; nqso++; log_say("Cannot rewrite the log file",0); }
            else free(keep.raw);
        }
        log_confirm=0; if(log_sel>=nqso) log_sel=nqso-1; if(log_sel<0) log_sel=0;
    }
    else if(rig_hit(rx,ry,200,382,80,28)) log_dlg=0;
}
static void log_dlg_key(KeySym ks) {
    if(ks==XK_Escape||ks==XK_Return||ks==XK_KP_Enter) log_dlg=0;
    else if(ks==XK_Up) log_dlg_select(-1);
    else if(ks==XK_Down) log_dlg_select(1);
    else if(ks==XK_Prior) log_dlg_select(-LROWS);
    else if(ks==XK_Next) log_dlg_select(LROWS);
}
static void draw_decode_text_line_impl(void) {
    int cy=112+WF_H+8;
    int ty=cy+CTRL_H+8;
    int order[NCH], n=ch_list(order), rows=rx_rows(), act=atomic_load(&act_ch);
    int first=0; { int ai=0; for(int k=0;k<n;k++) if(order[k]==act) ai=k; if(ai>=rows) first=ai-rows+1; }
    static char tails[NCH][1030]; char waiting[sizeof decode_text];
    int fit=(width-150-130)/7; if(fit<10) fit=10; if(fit>1000) fit=1000;
    pthread_mutex_lock(&decode_text_mutex);
    for(int r=0;r<rows;r++) { Chan *c=&chans[order[first+r]]; int st=c->len>fit?c->len-fit:0; snprintf(tails[r],sizeof tails[r],"%s",c->buf+st); }
    snprintf(waiting,sizeof waiting,"%s",decode_text);
    pthread_mutex_unlock(&decode_text_mutex);
    fill(14,ty+7,width-28,rows*22,c.black);
    for(int r=0;r<rows;r++) {
        int ci=order[first+r], y=ty+7+r*22;
        int op=atomic_load(&chans[ci].open);
        if(ci==act&&n>1) { fill(14,y,width-28,22,mixc_(c.black,c.acc,0.12)); fill(14,y,2,22,c.acc); }
        char head[48];
        if(ci==act&&atomic_load(&tx_state)!=0) { snprintf(head,sizeof head,"%d TX %7.1f",ci+1,(double)atomic_load(&tune_req_mhz)/1000.0); txt(20,y+16,head,c.red); }
        else { snprintf(head,sizeof head,"%d %s %7.1f",ci+1,op?"RX":"rx",(double)atomic_load(&chans[ci].freq_mhz)/1000.0); txt(20,y+16,head,op?c.acc:c.muted);
               if(atomic_load(&rx_mode)&&op) { char sn[24]; snprintf(sn,sizeof sn,"%+.0f dB",(double)atomic_load(&chans[ci].dx_snr10)/10.0); txt(width-170,y+16,sn,c.yellow); } }
        const char *tx=tails[r];
        txt(150,y+16,(!tx[0]&&n==1)?waiting:tx,c.green);
        if(n>1) { rect(width-100,y+3,18,16,c.grid); txt(width-94,y+15,"x",c.muted); }
    }
    button(width-76,ty+10,56,22,"Clear",0);
}
static void draw_decode_text_line(void) {
    int ty=112+WF_H+8+CTRL_H+8, rr=rx_rows();
    begin_buf(14,ty+7,width-28,rr*22+4); fill(14,ty+7,width-28,rr*22+4,c.black);
    draw_decode_text_line_impl();
    end_buf();
}
static void nudge_tune(double d){ tuned+=d; if(tuned<100)tuned=100; if(tuned>4000)tuned=4000; }
static void tune_x(int x,int left,int w){ tuned=freq_at_x(x,left,w); if(tuned<100)tuned=100; if(tuned>4000)tuned=4000; }
static void usage(const char *prog) {
    fprintf(stderr,"Usage: %s [-r host:port|none] [-c CALLSIGN]\n"
                   "  The radio is normally set up in the program (Radio button): the program then\n"
                   "  starts and stops Hamlib's rigctld by itself and remembers the settings.\n"
                   "  -r  use an already running rigctld instead ('none' = no PTT control / VOX)\n"
                   "  -c  your callsign (saved; used by the macros)\n"
                   "  -l  ADIF log file (default ~/digipan_log.adi)\n",prog);
}
/* ---------- TX level dialog ----------
 * A steady tone is transmitted while the drive is set, by hand or by the search in txlevel.c, with the radio's
 * ALC, power and SWR meters read over CAT (as in SSTV Next and FT-8 Next). */
#define LVL_H 486
#define LVL_BX 110                                 /* bars: x and width inside the dialog */
#define LVL_BW 400
#define LVL_STEP_S   1.3           /* one level per step: the sound card's buffer (Windows) + ALC + CAT */
#define LVL_SETTLE_S 0.85          /* meter readings this soon after a change are ignored */
#define LVL_FIRST_S  1.5           /* PTT switching and the first CAT round trip */
static int lvl_mode=0;                             /* 0 idle, 1 automatic search, 2 manual */
static int lvl_onair=0;                            /* the level tone reached the air */
static int lvl_hiswr=0;                            /* manual mode: high SWR readings in a row */
static int lvl_has_alc=0, lvl_has_swr=0, lvl_lost=0;   /* search: meters seen in this run, steps without them */
static double lvl_db=0.0;                          /* the level shown / tried */
static double lvl_peak=0.0;                        /* highest power reading of this run */
static unsigned lvl_seen=0;                        /* meter readings taken */
static txl_search lvl_s;                           /* the automatic search */
static double lvl_t=0.0;                           /* when the current step started */
static double lvl_alc, lvl_swr, lvl_pw; static int lvl_npw, lvl_nrd;   /* the step's readings */
static char lvl_msg[400]; static unsigned long lvl_msgc;
typedef struct { unsigned seq; int has[4]; double v[4]; } lvl_meters;   /* ALC, power 0..1, watts, SWR */
static lvl_meters lvl_m;
static pthread_mutex_t lvl_m_mutex=PTHREAD_MUTEX_INITIALIZER;
static atomic_int lvl_gen=0;                       /* a meter thread runs while its number is the current one */

static void *lvl_meter_worker(void *arg) {
    int gen=(int)(intptr_t)arg;
    static const char *nm[4]={"ALC","RFPOWER_METER","RFPOWER_METER_WATTS","SWR"};
    int bad[4]={0}, good[4]={0};
    while(atomic_load(&lvl_gen)==gen) {
        lvl_meters m; memset(&m,0,sizeof m);
        for(int k=0;k<4;k++) {
            if(bad[k]>=3&&!good[k]) continue;      /* this radio does not report it */
            int r=rig_get_level(nm[k],&m.v[k]);
            if(r==0) { m.has[k]=good[k]=1; bad[k]=0; } else if(r==-2) bad[k]++;
            if(atomic_load(&lvl_gen)!=gen) return NULL;
        }
        pthread_mutex_lock(&lvl_m_mutex);
        m.seq=lvl_m.seq+1; lvl_m=m;
        pthread_mutex_unlock(&lvl_m_mutex);
        msleep_ms(150);
    }
    return NULL;
}
static void lvl_set_msg(unsigned long col,const char *m) { snprintf(lvl_msg,sizeof lvl_msg,"%s",m); lvl_msgc=col; }
static void lvl_set_db(double db) { tx_level_set(db); lvl_db=round(atomic_load(&tx_level_cdb)/10.0)/10.0; tx_level_set(lvl_db); }
static void lvl_meters_clear(void) { pthread_mutex_lock(&lvl_m_mutex); memset(&lvl_m,0,sizeof lvl_m); pthread_mutex_unlock(&lvl_m_mutex); lvl_seen=0; }
static void lvl_stop(void) {
    atomic_fetch_add(&lvl_gen,1);                  /* the meter thread ends */
    if(lvl_mode && atomic_load(&tx_tone)) tx_abort_now();
    lvl_mode=0;
}
static void lvl_open(void) {
    if(tx_active()) { tx_set_msg("Wait for the end of the transmission (or abort)"); return; }
    lvl_dlg=1; lvl_mode=0; lvl_peak=0; audio_menu=0;
    lvl_set_db(cfg_txlevel);
    lvl_meters_clear();
    if(atomic_load(&rig_enabled)) lvl_set_msg(c.text,"Press Automatic or Manual to start the tone. Esc stops it at once.");
    else lvl_set_msg(c.yellow,"No CAT link to the radio, so only Manual works: watch the ALC meter on the radio.");
}
static void lvl_close(void) { lvl_stop(); lvl_dlg=0; tx_level_set(cfg_txlevel); }
static void lvl_start(int mode) {
    if(tx_active()||atomic_load(&rig_busy)) { lvl_set_msg(c.yellow,"Wait for the end of the transmission or of the radio setup."); return; }
    if(mode==1&&!atomic_load(&rig_enabled)) return;
    if(mode==1) { txl_params p; txl_defaults(&p); p.min_db=TX_LEVEL_MIN; p.max_db=TX_LEVEL_MAX; txl_init(&lvl_s,&p); lvl_set_db(lvl_s.gain); }
    lvl_mode=mode; lvl_onair=0; lvl_peak=0; lvl_t=0;
    lvl_alc=lvl_swr=-1; lvl_pw=0; lvl_npw=lvl_nrd=0;
    lvl_hiswr=0; lvl_has_alc=lvl_has_swr=lvl_lost=0;
    lvl_meters_clear();
    if(atomic_load(&rig_enabled)) {
        pthread_t th; int gen=atomic_fetch_add(&lvl_gen,1)+1;
        if(pthread_create(&th,NULL,lvl_meter_worker,(void*)(intptr_t)gen)==0) pthread_detach(th);
    }
    lvl_set_msg(c.acc,mode==1?"On the air: the level rises step by step...":"On the air. Raise the level until the radio's ALC meter just starts to move, then go back 1-2 dB to where it stays still. Then Apply.");
    tx_set_msg(""); atomic_store(&tx_tone,1); atomic_store(&tx_req,1);
}
static void lvl_finish(void) {
    char m[400], db[16];
    lvl_stop();
    double r=lvl_s.result;
    snprintf(db,sizeof db,"%+.1f dB",r);
    unsigned long col=c.green;
    switch(lvl_s.reason) {
    case TXL_R_ALC_KNEE:
        snprintf(m,sizeof m,"Done: %s. The ALC started to act 1 dB higher, so the level stays just below it. Press Apply to keep it.",db); break;
    case TXL_R_POWER_PLATEAU:
        if(txl_had_alc(&lvl_s)) snprintf(m,sizeof m,"Done: %s. Here the output reaches about 90 %% of its peak; above it the power does not grow, the signal would only be distorted. Press Apply to keep it.",db);
        else snprintf(m,sizeof m,"Done: %s. The radio gave no ALC reading; here the output reaches about 90 %% of its peak, above it the power does not grow. Press Apply to keep it.",db);
        break;
    case TXL_R_MAX_DRIVE:
        col=c.yellow;
        snprintf(m,sizeof m,"Even the highest level (%+.0f dB, full scale) did not move the ALC or fill the output. Raise the sound card's output volume (%s) or the radio's DATA / USB input level menu, then run it again.",TX_LEVEL_MAX,
#ifdef _WIN32
                 "Windows sound settings: the radio's USB audio CODEC"
#else
                 "pavucontrol or alsamixer: the radio's USB audio CODEC"
#endif
                 ); break;
    case TXL_R_NO_OUTPUT:
        col=c.red; snprintf(m,sizeof m,"No output power was measured. Check that the PTT works and that the radio takes its audio from the rear DATA / USB input."); break;
    case TXL_R_HIGH_SWR:
        col=c.red; snprintf(m,sizeof m,"Stopped: high SWR. Check the antenna or the tuner before you transmit!"); break;
    case TXL_R_NO_METERS:
        col=c.yellow; snprintf(m,sizeof m,"The radio reports neither ALC nor power over CAT. Use Manual and watch the ALC meter on the radio."); break;
    case TXL_R_TOO_HOT:
        col=c.yellow;
        snprintf(m,sizeof m,"The ALC acts even at the lowest level: the sound card's output is too loud. Turn down the radio's USB audio CODEC volume (%s), then run it again.",
#ifdef _WIN32
                 "Windows sound settings"
#else
                 "pavucontrol or alsamixer"
#endif
                 ); break;
    default: m[0]=0;
    }
    lvl_set_msg(col,m);
    if(lvl_s.state==TXL_DONE||lvl_s.reason==TXL_R_TOO_HOT) lvl_set_db(r); else lvl_set_db(cfg_txlevel);
}
static void lvl_tx_msg(char *m,size_t n) { pthread_mutex_lock(&tx_msg_mutex); snprintf(m,n,"%s",tx_msg); pthread_mutex_unlock(&tx_msg_mutex); }
/* called every loop; 1: the dialog has to be drawn again */
static int lvl_tick(void) {
    if(!lvl_dlg) return 0;
    char tm[130];
    if(!lvl_mode) {                                /* the dialog covers the TX line: a stuck PTT must show here */
        if(tx_active()) return 0;
        lvl_tx_msg(tm,sizeof tm);
        if(!strstr(tm,"PTT OFF FAILED")||!strcmp(lvl_msg,tm)) return 0;
        lvl_set_msg(c.red,tm); return 1;
    }
    if(!tx_active()) {                             /* PTT or sound card error, or the time limit: the reason is in the TX message */
        lvl_tx_msg(tm,sizeof tm);
        lvl_stop(); lvl_set_msg(c.red,tm[0]?tm:"The level tone ended."); return 1;
    }
    double now=mono_now();
    int chg=0;
    if(!lvl_onair) {
        if(atomic_load(&tx_state)!=2) return 0;
        lvl_onair=1; lvl_t=now+LVL_FIRST_S-LVL_STEP_S; chg=1;
    }
    lvl_meters m;
    pthread_mutex_lock(&lvl_m_mutex); m=lvl_m; pthread_mutex_unlock(&lvl_m_mutex);
    if(m.seq!=lvl_seen) {
        lvl_seen=m.seq; chg=1;
        double pw=m.has[2]?m.v[2]:m.has[1]?m.v[1]:-1.0;
        if(pw>lvl_peak) lvl_peak=pw;
        if(lvl_mode==2&&now-lvl_t>=LVL_SETTLE_S) {       /* two readings in a row: one spike does not stop the tone */
            lvl_hiswr=m.has[3]&&m.v[3]>3.0?lvl_hiswr+1:0;
            if(lvl_hiswr>=2) { lvl_stop(); lvl_set_msg(c.red,"Stopped: high SWR. Check the antenna or the tuner before you transmit!"); return 1; }
        }
        if(lvl_mode==1&&now-lvl_t>=LVL_SETTLE_S) {
            if(m.has[0]&&m.v[0]>lvl_alc) lvl_alc=m.v[0];
            if(m.has[3]&&m.v[3]>lvl_swr) lvl_swr=m.v[3];
            if(pw>=0) { lvl_pw+=pw; lvl_npw++; }
            lvl_nrd++;
        }
    }
    if(lvl_mode==1&&now-lvl_t>=LVL_STEP_S&&(lvl_nrd>0||now-lvl_t>=LVL_STEP_S+1.5)) {
        txl_sample s; memset(&s,0,sizeof s);
        s.gain_db=lvl_s.gain;
        if(lvl_alc>=0) { s.has_alc=1; s.alc=lvl_alc; }
        if(lvl_swr>=0) { s.has_swr=1; s.swr=lvl_swr; }
        if(lvl_npw) { s.has_power=1; s.power=lvl_pw/lvl_npw; }
        lvl_alc=lvl_swr=-1; lvl_pw=0; lvl_npw=lvl_nrd=0;
        if((lvl_has_alc&&!s.has_alc)||(lvl_has_swr&&!s.has_swr)) {   /* never go on blind: hold the level once, then stop */
            if(++lvl_lost<2) { lvl_t=now; return 1; }
            lvl_stop(); lvl_set_db(cfg_txlevel);
            lvl_set_msg(c.red,"Stopped: a meter reading was lost during the search (CAT link?). Check the connection and run it again.");
            return 1;
        }
        lvl_lost=0; lvl_has_alc|=s.has_alc; lvl_has_swr|=s.has_swr;
        if(txl_feed(&lvl_s,&s)==TXL_RUNNING) {
            lvl_set_db(lvl_s.gain); lvl_t=now;
            char t[120]; snprintf(t,sizeof t,"On the air: step %d, trying %+.1f dB...",lvl_s.n+1,lvl_s.gain);
            lvl_set_msg(c.acc,t);
        } else lvl_finish();
        chg=1;
    }
    return chg;
}
/* a horizontal meter: frac 0..1 */
static void lvl_bar(int x,int y,int w,double frac,unsigned long col) {
    fill(x,y,w,16,c.black); rect(x,y,w,16,c.grid);
    if(frac>0) { int fw=(int)lround((w-4)*(frac>1?1:frac)); if(fw>0) fill(x+2,y+2,fw,12,col); }
}
/* word wrapped text, returns the y after the last line */
static int lvl_wrap(int x,int y,int w,const char *s,unsigned long col) {
    char ln[200];
    while(*s) {
        int n=0, cut=0;
        while(s[n] && n<(int)sizeof ln-1) {
            if(s[n]==' ') { memcpy(ln,s,n); ln[n]=0; if(tw(ln)<=w) cut=n; else break; }
            n++;
        }
        memcpy(ln,s,n); ln[n]=0;
        if(tw(ln)>w && cut) { n=cut; ln[n]=0; }
        txt(x,y,ln,col); y+=16; s+=n;
        while(*s==' ') s++;
    }
    return y;
}
static void draw_lvl_dialog(void) {
    if(!lvl_dlg) return;
    int dx=(width-DLG_W)/2, dy=DLG_Y, w=DLG_W;
    dlg_frame(dx,dy,w,LVL_H);
    txt(dx+20,dy+26,"TX level",c.text);
    txt(dx+w-200,dy+26,lvl_mode?"Esc: stop the tone":"Esc: close",c.muted);
    int y=lvl_wrap(dx+20,dy+58,w-40,"Sends a steady tone on the tuned frequency. Set the level just below the point where the radio's ALC starts to act: a clean signal at nearly the set power.",c.text);
    lvl_wrap(dx+20,y+8,w-40,"Before you start: antenna or dummy load on the radio, a free frequency (up to 60 s on the air), the wanted power set on the radio, USB / DATA mode.",c.muted);
    int ry=dy+172; char b[64];
    int zx=dx+LVL_BX+(int)lround((0-TX_LEVEL_MIN)/(TX_LEVEL_MAX-TX_LEVEL_MIN)*LVL_BW);
    int px=dx+LVL_BX+(int)lround((lvl_db-TX_LEVEL_MIN)/(TX_LEVEL_MAX-TX_LEVEL_MIN)*LVL_BW);
    txt(dx+20,ry+19,"TX level",c.muted);
    button(dx+LVL_BX-34,ry+1,28,26,"<",0);
    lvl_bar(dx+LVL_BX,ry+6,LVL_BW,(lvl_db-TX_LEVEL_MIN)/(TX_LEVEL_MAX-TX_LEVEL_MIN),lvl_mode?c.red:c.accd);
    line(zx,ry+2,zx,ry+26,c.text);
    rfill(px-4,ry+4,9,20,3,c.acc);
    button(dx+LVL_BX+LVL_BW+6,ry+1,28,26,">",0);
    snprintf(b,sizeof b,"%+.1f dB",lvl_db); txt(dx+LVL_BX+LVL_BW+44,ry+19,b,c.text);
    txt(dx+LVL_BX,ry+42,"-40",c.muted); txt(zx-tw("0 (normal)")/2,ry+42,"0 (normal)",c.muted); txt(dx+LVL_BX+LVL_BW-tw("+6"),ry+42,"+6",c.muted);
    lvl_meters m;
    pthread_mutex_lock(&lvl_m_mutex); m=lvl_m; pthread_mutex_unlock(&lvl_m_mutex);
    int live=lvl_mode&&m.seq, my=ry+56;
    txt(dx+20,my+13,"ALC",c.muted);
    lvl_bar(dx+LVL_BX,my,LVL_BW,live&&m.has[0]?m.v[0]:0,live&&m.has[0]&&m.v[0]>=0.10?c.red:c.green);
    if(live&&m.has[0]) snprintf(b,sizeof b,"%.0f %%",100*m.v[0]); else snprintf(b,sizeof b,"-");
    txt(dx+LVL_BX+LVL_BW+12,my+13,b,c.text);
    my+=26;
    txt(dx+20,my+13,"Power",c.muted);
    int hp=m.has[2]||m.has[1]; double pw=m.has[2]?m.v[2]:m.v[1], frac=live&&hp&&lvl_peak>0?pw/lvl_peak:0;
    lvl_bar(dx+LVL_BX,my,LVL_BW,frac,c.teal);
    if(live&&hp&&m.has[2]) snprintf(b,sizeof b,"%.0f%% %.0fW",100*frac,m.v[2]); else if(live&&hp) snprintf(b,sizeof b,"%.0f %%",100*frac); else snprintf(b,sizeof b,"-");
    txt(dx+LVL_BX+LVL_BW+12,my+13,b,c.text);
    my+=26;
    txt(dx+20,my+13,"SWR",c.muted);
    if(live&&m.has[3]) snprintf(b,sizeof b,"%.1f",m.v[3]); else snprintf(b,sizeof b,"-");
    txt(dx+LVL_BX,my+13,b,live&&m.has[3]&&m.v[3]>3.0?c.red:c.text);
    txt(dx+LVL_BX+60,my+13,atomic_load(&rig_enabled)?"power: share of the highest reading":"meters need CAT (Radio dialog)",c.muted);
    int sy=my+40;
    line(dx+20,sy-10,dx+w-20,sy-10,c.grid);
    lvl_wrap(dx+20,sy+14,w-40,lvl_msg,lvl_msgc);
    int by=dy+LVL_H-46;
    if(atomic_load(&rig_enabled)) button(dx+20,by,120,28,lvl_mode==1?"Searching...":"Automatic",lvl_mode==1);
    button(dx+146,by,90,28,"Manual",lvl_mode==2);
    button(dx+242,by,80,28,"Stop",0);
    snprintf(b,sizeof b,"now %+.1f dB",cfg_txlevel); txt(dx+334,by+19,b,c.muted);
    button(dx+w-200,by,90,28,"Apply",lvl_mode==0&&fabs(lvl_db-cfg_txlevel)>0.05);
    button(dx+w-104,by,84,28,"Cancel",0);
}
static void lvl_apply(void) {
    if(lvl_mode==1) return;                        /* the level being tried may be too hot */
    lvl_stop(); cfg_txlevel=lvl_db; rig_cfg_save(); lvl_dlg=0;
    char m[80]; snprintf(m,sizeof m,"TX level %+.1f dB saved",cfg_txlevel); tx_set_msg(m);
}
static void lvl_nudge(double d) { if(lvl_mode!=1) lvl_set_db(lvl_db+d); }
static void lvl_dlg_click(int bx,int by,int btn) {
    if(btn==4||btn==5) { lvl_nudge(btn==4?0.5:-0.5); return; }
    if(btn!=1) return;
    int rx=bx-(width-DLG_W)/2, ry=by-DLG_Y, lb=LVL_H-46;
    if(rig_hit(rx,ry,LVL_BX-34,173,28,26)) lvl_nudge(-0.5);
    else if(rig_hit(rx,ry,LVL_BX+LVL_BW+6,173,28,26)) lvl_nudge(0.5);
    else if(rig_hit(rx,ry,LVL_BX,172,LVL_BW,28)) { if(lvl_mode!=1) lvl_set_db(TX_LEVEL_MIN+(rx-LVL_BX)*(TX_LEVEL_MAX-TX_LEVEL_MIN)/LVL_BW); }
    else if(atomic_load(&rig_enabled)&&rig_hit(rx,ry,20,lb,120,28)) { if(!lvl_mode) lvl_start(1); }
    else if(rig_hit(rx,ry,146,lb,90,28)) { if(!lvl_mode) lvl_start(2); }
    else if(rig_hit(rx,ry,242,lb,80,28)) { if(lvl_mode) { lvl_stop(); lvl_set_msg(c.muted,"Stopped."); } }
    else if(rig_hit(rx,ry,DLG_W-200,lb,90,28)) lvl_apply();
    else if(rig_hit(rx,ry,DLG_W-104,lb,84,28)) lvl_close();
}
static void lvl_dlg_key(KeySym ks) {
    if(ks==XK_Escape) { if(lvl_mode) { lvl_stop(); lvl_set_msg(c.muted,"Stopped."); } else lvl_close(); }
    else if(ks==XK_Left||ks==XK_Down) lvl_nudge(-0.5);
    else if(ks==XK_Right||ks==XK_Up) lvl_nudge(0.5);
}
int main(int argc,char **argv) {
    rig_cfg_load();
    pskr=pskrep_new("DigiPan Next " DP_VERSION); pskr_apply();
    for(int i=1;i<argc;i++) {
        if(!strcmp(argv[i],"-r") && i+1<argc) {
            const char *a=argv[++i];
            cli_rig=1;
            if(!strcmp(a,"none")) { rig_enabled=0; ptt_route=0; }
            else {
                const char *col=strrchr(a,':');
                if(col) { size_t n=(size_t)(col-a); if(n>=sizeof rig_host) n=sizeof rig_host-1; memcpy(rig_host,a,n); rig_host[n]=0; rig_port=atoi(col+1); }
                else snprintf(rig_host,sizeof rig_host,"%.60s",a);
                if(rig_port<=0||rig_port>65535) { usage(argv[0]); return 1; }
                rig_enabled=1; ptt_route=1; snprintf(rig_status,sizeof rig_status,"Rig: external rigctld %s:%d",rig_host,rig_port);
            }
        } else if(!strcmp(argv[i],"-l") && i+1<argc) {
            snprintf(log_path,sizeof log_path,"%.290s",argv[++i]);
        } else if(!strcmp(argv[i],"-c") && i+1<argc) {
            snprintf(my_call,sizeof my_call,"%.20s",argv[++i]);
            for(char *q=my_call;*q;q++) if(*q>='a'&&*q<='z') *q=(char)(*q-32);
        } else { usage(argv[0]); return strcmp(argv[i],"-h")?1:0; }
    }
    log_open();
#ifdef _WIN32
    _fmode=_O_BINARY; wp_net_init();
    signal(SIGINT,on_signal); signal(SIGTERM,on_signal);
#else
    signal(SIGINT,on_signal); signal(SIGTERM,on_signal); signal(SIGHUP,on_signal);
    signal(SIGPIPE,SIG_IGN);
#endif
    dpy=XOpenDisplay(NULL);
    if(!dpy){ fprintf(stderr,"Cannot open X display. Run inside an X11 desktop session.\n"); return 1; }
    scr=DefaultScreen(dpy); init_palette();
    ui_z=(cfg_uiscale?cfg_uiscale==150:(DisplayWidth(dpy,scr)>=1400&&DisplayHeight(dpy,scr)>=1000))?3:2;
    ui_fit(&width,&height);
    win=XCreateSimpleWindow(dpy,RootWindow(dpy,scr),40,40,(unsigned)ui_s(width),(unsigned)ui_s(height),1,WhitePixel(dpy,scr),c.bg);
    XStoreName(dpy,win,"DigiPan Next " DP_VERSION);
    XSelectInput(dpy,win,ExposureMask|KeyPressMask|ButtonPressMask|ButtonReleaseMask|PointerMotionMask|StructureNotifyMask);
    ui_hints();
    XSetIOErrorHandler(on_x_io_error);
    Atom wm_delete=XInternAtom(dpy,"WM_DELETE_WINDOW",False);
    XSetWMProtocols(dpy,win,&wm_delete,1);
    gc=XCreateGC(dpy,win,0,NULL); ui_set_font(dpy,gc); XMapWindow(dpy,win);
    enumerate_audio_devices();
    psk31_init();
    { int c0=ch_add(tuned); (void)c0; atomic_store(&act_ch,0); }
    atomic_store(&tune_req_mhz,(int)lrint(tuned*1000.0));
    tx_enc=psk31_enc_new(AUDIO_RATE,tuned);
    if(tx_enc) { psk31_enc_set_amplitude(tx_enc,TX_AMPL); psk31_enc_set_tx(tx_enc,0); }
    if(atomic_load(&rx_mode)) dx_enc=pskdx_enc_new(atomic_load(&rx_mode)-1,tuned,TX_AMPL);
    if(!cli_rig && ((cfg_cat && cfg_model>0) || cfg_ptt>=2)) rig_job(0);   /* start the saved radio link (in the background) */
    atomic_store(&tx_running,1);
    pthread_create(&tx_thread,NULL,tx_worker,NULL);
    atomic_store(&audio_running,1);
    pthread_create(&audio_thread,NULL,audio_capture_worker,NULL);
    update_waterfall_row(width-66, WF_H);
    struct timespec pause={0,40000000};
    unsigned refresh_ticks=0;
    int quit=0;
    while(!quit){
        if(quit_sig) quit=1;
        while(XPending(dpy)){
            XEvent e; XNextEvent(dpy,&e);
            if(e.type==ButtonPress||e.type==ButtonRelease) { e.xbutton.x=ui_u(e.xbutton.x); e.xbutton.y=ui_u(e.xbutton.y); }
            else if(e.type==MotionNotify) { e.xmotion.x=ui_u(e.xmotion.x); e.xmotion.y=ui_u(e.xmotion.y); }
            else if(e.type==ConfigureNotify) { e.xconfigure.width=ui_uw(e.xconfigure.width); e.xconfigure.height=ui_uw(e.xconfigure.height); }
            if(e.type==Expose) {
                /* X11 can send many Expose events while the window is moved.
                   Redraw only after the final event in the exposure batch. */
                if (e.xexpose.count == 0) draw();
            }
            else if(e.type==ClientMessage) {
                if((Atom)e.xclient.data.l[0]==wm_delete) quit=1;
            }
            else if(e.type==ConfigureNotify) {
                int new_width=e.xconfigure.width, new_height=e.xconfigure.height;
                if (new_width != width || new_height != height) {
                    width=new_width;
                    height=new_height;
                    draw();
                }
            }
            else if(e.type==KeyPress){
                char kb[16]; KeySym ks=NoSymbol;
                int kl=XLookupString(&e.xkey,kb,(int)sizeof kb,&ks,NULL);
                if(map_on) { if(ks==XK_Escape) map_close(); continue; }
                if(band_menu) { band_menu=0; draw(); if(ks==XK_Escape) continue; }   /* any key closes it, then acts as usual */
                if(lvl_dlg) { lvl_dlg_key(ks); dlg_redraw(!lvl_dlg,draw_lvl_dialog,LVL_H); continue; }
                if(lk_dlg) { lk_dlg_key(ks,kb,kl); dlg_redraw(!lk_dlg,draw_lk_dialog,LK_H); continue; }
                if(pk_dlg) { pk_dlg_key(ks,kb,kl); pk_redraw(); continue; }
                if(rig_dlg) { rig_dlg_key(ks,kb,kl); dlg_redraw(!rig_dlg,draw_rig_dialog,DLG_H); continue; }
                if(mac_dlg) { mac_dlg_key(ks,kb,kl); dlg_redraw(!mac_dlg,draw_mac_dialog,DLG_MH); if(mac_dlg) { draw_macro_bar(); XFlush(dpy); } continue; }
                if(log_dlg) { log_dlg_key(ks); dlg_redraw(!log_dlg,draw_log_dialog,DLG_LH); continue; }
                if(log_focus>=0) { log_key(ks,kb,kl); if(log_dlg) draw(); else { draw_log_bar(); XFlush(dpy); } continue; }
                int txon=tx_active();
                if(ks==XK_Escape) { if(txon) { tx_abort_now(); draw(); } else quit=1; }
                else if(ks>=XK_F1 && ks<XK_F1+NMAC) { mac_fire((int)(ks-XK_F1)); draw(); }
                else if(ks==XK_Left){double old=tuned;nudge_tune(-1.0);draw_tuning_change(old);}
                else if(ks==XK_Right){double old=tuned;nudge_tune(+1.0);draw_tuning_change(old);}
                else if(txon && (ks==XK_Return||ks==XK_KP_Enter)) { atomic_store(&tx_manual,1); tx_type("\r\n"); draw_tx_line(); }
                else if(txon && kl>0) { atomic_store(&tx_manual,1); for(int i=0;i<kl;i++) if(kb[i]>=32 && kb[i]<=126) tx_type_char(kb[i]); draw_tx_line(); }
                else if(!txon && ks==XK_q) quit=1;
            }
            else if(e.type==ButtonPress){
                if(map_on) { map_press(e.xbutton.x,e.xbutton.y,(int)e.xbutton.button); continue; }
                if(band_menu) {                                  /* the click belongs to the menu: a row selects, anything else closes */
                    int r=e.xbutton.button==1?band_row(e.xbutton.x,e.xbutton.y,width-BAND_TBX):-1;
                    band_menu=0; if(r>=0) band_select(r);
                    draw(); continue;
                }
                if(lvl_dlg) { lvl_dlg_click(e.xbutton.x,e.xbutton.y,(int)e.xbutton.button); dlg_redraw(!lvl_dlg,draw_lvl_dialog,LVL_H); continue; }
                if(e.xbutton.button==1 && e.xbutton.x>=width-BAND_TBX && e.xbutton.x<width-BAND_TBX+90 && e.xbutton.y>=6 && e.xbutton.y<28 && !rig_dlg && !mac_dlg && !log_dlg && !pk_dlg && !lk_dlg) {
                    int was_audio=audio_menu; audio_menu=0; band_menu=1;
                    if(was_audio) draw(); else { draw_band_menu_overlay(); XFlush(dpy); }
                    continue;
                }
                if(e.xbutton.button==1 && e.xbutton.x>=width-LVL_TBX && e.xbutton.x<width-LVL_TBX+90 && e.xbutton.y>=6 && e.xbutton.y<28 && !rig_dlg && !mac_dlg && !log_dlg && !pk_dlg && !lk_dlg) {
                    lvl_open(); draw(); continue;
                }
                if(e.xbutton.button==1 && e.xbutton.x>=width-SIZE_BX && e.xbutton.x<width-SIZE_BX+90 && e.xbutton.y>=6 && e.xbutton.y<28 && !rig_dlg && !mac_dlg && !log_dlg && !pk_dlg && !lk_dlg) {
                    ui_toggle_size(); continue;
                }
                if(e.xbutton.button==1 && e.xbutton.x>=770 && e.xbutton.x<=910 && e.xbutton.y>=43 && e.xbutton.y<=75 && !rig_dlg && !mac_dlg && !log_dlg && !lk_dlg) {
                    pk_dlg=1; pk_focus=0; ed_reset(); if(!pk_last&&pskrep_loc_valid(my_loc)) pk_refresh();
                    draw(); continue;
                }
                if(e.xbutton.button==1 && e.xbutton.x>=470 && e.xbutton.x<=586 && e.xbutton.y>=43 && e.xbutton.y<=75 && !rig_dlg && !mac_dlg && !log_dlg && !pk_dlg && !lk_dlg) {
                    wf_pal_idx=(wf_pal_idx+1)%3; build_palette(wf_pal_idx); rig_cfg_save(); draw(); continue;
                }
                if(e.xbutton.button==1 && e.xbutton.x>=596 && e.xbutton.x<=746 && e.xbutton.y>=43 && e.xbutton.y<=75 && !rig_dlg && !mac_dlg && !log_dlg && !pk_dlg && !lk_dlg) {
                    if(tx_active()) tx_set_msg("Stop the transmission before changing the mode"); else { set_rx_mode((atomic_load(&rx_mode)+1)%3); rig_cfg_save(); }
                    draw(); continue;
                }
                if(lk_dlg) { lk_dlg_click(e.xbutton.x,e.xbutton.y,(int)e.xbutton.button); dlg_redraw(!lk_dlg,draw_lk_dialog,LK_H); continue; }
                if(pk_dlg) { pk_dlg_click(e.xbutton.x,e.xbutton.y,(int)e.xbutton.button); pk_redraw(); continue; }
                if(rig_dlg) { rig_dlg_click(e.xbutton.x,e.xbutton.y,(int)e.xbutton.button); dlg_redraw(!rig_dlg,draw_rig_dialog,DLG_H); continue; }
                if(mac_dlg) { mac_dlg_click(e.xbutton.x,e.xbutton.y,(int)e.xbutton.button); dlg_redraw(!mac_dlg,draw_mac_dialog,DLG_MH); if(mac_dlg) { draw_macro_bar(); XFlush(dpy); } continue; }
                if(log_dlg) { log_dlg_click(e.xbutton.x,e.xbutton.y,(int)e.xbutton.button); dlg_redraw(!log_dlg,draw_log_dialog,DLG_LH); continue; }
                if(log_bar_click(e.xbutton.x,e.xbutton.y,(int)e.xbutton.button)) { if(log_dlg||lk_dlg) draw(); else { draw_log_bar(); XFlush(dpy); } continue; }
                if(e.xbutton.button==1 && e.xbutton.x>=width-76 && e.xbutton.x<width-20) {
                    int ty0=112+WF_H+8+CTRL_H+8;
                    if(e.xbutton.y>=ty0+10 && e.xbutton.y<ty0+32) { clear_rx_text(); draw_decode_text_line(); XFlush(dpy); continue; }
                    if(e.xbutton.y>=ty0+tx_dy()+58 && e.xbutton.y<ty0+tx_dy()+80) { clear_tx_text(); draw_tx_line(); XFlush(dpy); continue; }
                }
                if(e.xbutton.button==1 && e.xbutton.x>=width-860 && e.xbutton.x<=width-770 &&
                   e.xbutton.y>=112+WF_H+8+5 && e.xbutton.y<=112+WF_H+8+36) {
                    atomic_store(&auto_scan,!atomic_load(&auto_scan)); sc_ncand=0; rig_cfg_save();
                    if(atomic_load(&auto_scan)&&atomic_load(&rx_mode)!=0) log_say("Auto RX works in BPSK31 mode",0);
                    draw(); continue;
                }
                if(e.xbutton.button==1 && e.xbutton.x>=width-360 && e.xbutton.x<=width-270 &&
                   e.xbutton.y>=112+WF_H+8+5 && e.xbutton.y<=112+WF_H+8+36) { atomic_store(&afc_req,!atomic_load(&afc_req)); draw(); continue; }
                if(e.xbutton.button==1 && e.xbutton.x>=width-260 && e.xbutton.x<=width-170 &&
                   e.xbutton.y>=112+WF_H+8+5 && e.xbutton.y<=112+WF_H+8+36) { snap_save(); draw(); continue; }
                if(mac_bar_click(e.xbutton.x,e.xbutton.y,(int)e.xbutton.button)) { draw(); continue; }
                { int ty0=112+WF_H+8+CTRL_H+8, rows=rx_rows();
                  if((e.xbutton.button==1||e.xbutton.button==3) && e.xbutton.y>=ty0+7 && e.xbutton.y<ty0+7+rows*22 && e.xbutton.x>=14 && e.xbutton.x<width-14) {
                      int order[NCH], n=ch_list(order), act=atomic_load(&act_ch), first=0;
                      { int ai=0; for(int k=0;k<n;k++) if(order[k]==act) ai=k; if(ai>=rows) first=ai-rows+1; }
                      int r=(e.xbutton.y-ty0-7)/22; int ci=order[first+r];
                      if(e.xbutton.button==3 || (n>1 && e.xbutton.x>=width-100 && e.xbutton.x<width-82)) ch_remove(ci); else { ch_select(ci); if(e.xbutton.button==1) rx_click_call(ci,e.xbutton.x); }
                      draw(); continue;
                  } }
                int wy=112, wh=WF_H, left=48, pw=width-66;
                if(e.xbutton.button==1 && audio_menu &&
                   e.xbutton.x>=AM_X+AM_CW && e.xbutton.x<AM_X+2*AM_CW &&
                   e.xbutton.y>=AM_Y && e.xbutton.y<AM_Y+am_height()) {
                    int r=e.xbutton.y>=AM_TOP?(e.xbutton.y-AM_TOP)/25:-1;
                    if(r>=0 && r<=audio_out_count) {
                        if(tx_active()) tx_set_msg("Stop the transmission before changing the output");
                        else { if(r==0) cfg_audio_out[0]=0; else snprintf(cfg_audio_out,sizeof cfg_audio_out,"%s",audio_out_devices[r-1]); rig_cfg_save(); }
                    }
                    audio_menu=0; draw();
                }
                else if(e.xbutton.button==1 && audio_menu &&
                   e.xbutton.x>=AM_X && e.xbutton.x<AM_X+AM_CW &&
                   e.xbutton.y>=AM_Y && e.xbutton.y<AM_Y+am_height()) {
                    int idx=e.xbutton.y>=AM_TOP?(e.xbutton.y-AM_TOP)/25:-1;
                    if(idx>=0 && idx<audio_device_count && tx_active()) { tx_set_msg("Stop the transmission before changing the input"); audio_menu=0; draw(); }
                    else if(idx>=0 && idx<audio_device_count) {
                        audio_device_selected=idx;
                        pthread_mutex_lock(&audio_mutex); audio_wr=0; pthread_mutex_unlock(&audio_mutex); rx_clear_all();
                        pthread_mutex_lock(&decode_text_mutex); snprintf(decode_text,sizeof decode_text,"Waiting for signal..."); pthread_mutex_unlock(&decode_text_mutex);
                        if(audio_start(audio_devices[idx])==0) {
                            if(!atomic_load(&audio_ready))
                                snprintf(decode_text,sizeof decode_text,
                                         "Audio connected - waiting for PSK31 signal");
                        }
                        audio_menu=0;
                        draw();
                    } else {
                        audio_menu=0;
                        draw();
                    }
                }
                else if(e.xbutton.button==1 && e.xbutton.y>=43 && e.xbutton.y<=75 && e.xbutton.x>=374 && e.xbutton.x<=454) {
                    /* Refresh: read the sound card lists again (USB interface plugged in after start) */
                    if(tx_active()) tx_set_msg("Stop the transmission first");
                    else {
                        char cur[128]; snprintf(cur,sizeof cur,"%s",audio_devices[audio_device_selected]);
                        enumerate_audio_devices();
                        audio_device_selected=0; for(int i=0;i<audio_device_count;i++) if(!strcmp(audio_devices[i],cur)) audio_device_selected=i;
                    }
                    audio_menu=0; draw();
                }
                else if(e.xbutton.button==1 && e.xbutton.y>=43 &&
                        e.xbutton.y<=75 && e.xbutton.x>=104 && e.xbutton.x<=364) {
                    audio_menu=!audio_menu;
                    if (audio_menu) {
                        /* Opening the menu must not clear/redraw the main UI.
                           Draw only the dropdown; the waterfall and decoded
                           text area remain exactly as they were. */
                        draw_audio_menu_overlay();
                        XFlush(dpy);
                    } else {
                        /* Closing restores the area previously covered by
                           the dropdown and updates the audio-input button. */
                        draw();
                    }
                }
                else if((e.xbutton.button==2||(e.xbutton.button==1&&(e.xbutton.state&ControlMask))) && e.xbutton.y>=wy && e.xbutton.y<=wy+wh) {
                    double fc=freq_at_x(e.xbutton.x,left,pw); if(fc<300) fc=300; if(fc>3000) fc=3000;
                    int o=ch_near(fc,12.0,-1);
                    if(o>=0) ch_select(o);
                    else { int ni=ch_add(fc); if(ni>=0) ch_select(ni); else log_say("Maximum 8 channels",0); }
                    draw();
                }
                else if(e.xbutton.button==1 && e.xbutton.y>=wy &&
                        e.xbutton.y<=wy+wh) {
                    double fc=freq_at_x(e.xbutton.x,left,pw);
                    int o=ch_near(fc,12.0,atomic_load(&act_ch));
                    if(o>=0 && fabs(fc-tuned)>12.0) { ch_select(o); draw(); }
                    else {
                    double old=tuned;
                    tune_x(e.xbutton.x,left,pw);
                    drag_tune=1;
                    draw_tuning_change(old);
                    }
                }
                else if(e.xbutton.button==1 && e.xbutton.y>=wy+wh+8+5 && e.xbutton.y<=wy+wh+8+36 &&
                        e.xbutton.x>=width-460 && e.xbutton.x<=width-370) {
                    tx_toggle(); draw();
                }
                else if(e.xbutton.button==1 && e.xbutton.y>=wy+wh+8+5 && e.xbutton.y<=wy+wh+8+36 &&
                        e.xbutton.x>=width-760 && e.xbutton.x<=width-670) {
                    double nf=tuned+60.0; if(nf>FMAX) nf=tuned-60.0;
                    int ni=ch_add(nf); if(ni>=0) { ch_select(ni); } else log_say("Maximum 8 channels",0);
                    draw();
                }
                else if(e.xbutton.button==1 && e.xbutton.y>=wy+wh+8+5 && e.xbutton.y<=wy+wh+8+36 &&
                        e.xbutton.x>=width-660 && e.xbutton.x<=width-570) {
                    mac_dlg=1; mac_focus=1; ed_reset(); draw();
                }
                else if(e.xbutton.button==1 && e.xbutton.y>=wy+wh+8+5 && e.xbutton.y<=wy+wh+8+36 &&
                        e.xbutton.x>=width-560 && e.xbutton.x<=width-470) {
                    rig_dlg_open(); draw();
                }
                else if(e.xbutton.button==1 && e.xbutton.y>=wy+wh+8+5 && e.xbutton.y<=wy+wh+8+36 &&
                        e.xbutton.x>=width-160 && e.xbutton.x<=width-70) {
                    atomic_store(&tx_auto,!atomic_load(&tx_auto)); rig_cfg_save(); draw();
                }
                else if(e.xbutton.button==4){span*=0.8;center=tuned;clamp_view();draw();}
                else if(e.xbutton.button==5){span*=1.25;center=tuned;clamp_view();draw();}
            }
            else if(e.type==ButtonRelease) { drag_tune=0; map_drag=0; }
            else if(e.type==MotionNotify && map_on) map_motion(e.xmotion.x,e.xmotion.y);
            else if(e.type==MotionNotify && drag_tune){double old=tuned;tune_x(e.xmotion.x,48,width-66);draw_tuning_change(old);}
        }
        /*
         * Limit expensive X11 waterfall rendering to 5 frames/second.
         * The main event loop still handles input every 40 ms, but drawing
         * 200k+ waterfall pixels on every tick was saturating Xwayland.
         * Keep the dropdown static while open; its rectangle overlaps the
         * waterfall area. Resume updates as soon as it closes.
         */
        if(atomic_exchange(&pk_done,0)&&pk_dlg) pk_redraw();
        if(map_on&&map_dirty) map_redraw();
        if(lvl_tick()) dlg_redraw(0,draw_lvl_dialog,LVL_H);
        { static int last_rg=0; int g_=atomic_load(&rig_gen); if(g_!=last_rg) { last_rg=g_; if(rig_dlg) dlg_redraw(0,draw_rig_dialog,DLG_H); else if(!audio_menu&&!band_menu&&!mac_dlg&&!log_dlg&&!pk_dlg&&!lk_dlg&&!lvl_dlg) draw(); } }   /* Apply / Test PTT finished in the background */
        if(atomic_exchange(&hq_done,0)) { hq_apply(); if(lk_dlg) dlg_redraw(0,draw_lk_dialog,LK_H); else if(!rig_dlg&&!mac_dlg&&!log_dlg&&!pk_dlg&&!lvl_dlg) { draw_log_bar(); XFlush(dpy); } }
        { static int last_tx=-1; int t_=tx_active(); if(t_!=last_tx) { last_tx=t_; if(!rig_dlg&&!mac_dlg&&!log_dlg&&!pk_dlg && !lk_dlg&&!lvl_dlg) draw(); } }   /* TX started/ended by itself (Auto TX, time limit, PTT error): redraw the red frame, chip and button */
        { static int last_rows=-1; int rr_=rx_rows(); if(rr_!=last_rows) { last_rows=rr_; if(!rig_dlg&&!mac_dlg&&!log_dlg&&!pk_dlg && !lk_dlg&&!lvl_dlg) draw(); } }   /* channel count changed (also by Auto RX): redraw the whole layout, no stale TX line in the RX area */
        if (++refresh_ticks >= 5) {
            refresh_ticks = 0;
            { static int lt=0;
              if(++lt>=5 && !rig_dlg && !mac_dlg && !log_dlg && !pk_dlg && !lk_dlg&&!lvl_dlg) { lt=0; log_scan(); draw_log_bar(); } }
            if (!rig_dlg && !mac_dlg && !log_dlg && !pk_dlg && !lk_dlg&&!lvl_dlg) draw_decode_text_line();
            if (!audio_menu && !band_menu && !rig_dlg && !mac_dlg && !log_dlg && !pk_dlg && !lk_dlg&&!lvl_dlg) draw_tx_line();
            if (!audio_menu && !band_menu && !rig_dlg && !mac_dlg && !log_dlg && !pk_dlg && !lk_dlg&&!lvl_dlg) {
                int left=48, plotw=width-66;
                int wx=left, wy=112, ww=plotw, wh=WF_H;
                scope_update();
                update_spectrum_cache();
                sc_accumulate(); if(++sc_tick>=5) { sc_tick=0; sc_run(); pskr_scan(); }
                update_waterfall_row(ww, wh);
                draw_waterfall(wx, wy, ww, wh);
                XFlush(dpy);
            }
        }
        atomic_store(&tune_req_mhz,(int)lrint(tuned*1000.0));
        nanosleep(&pause,NULL);
    }
    tx_shutdown();                                   /* releases the PTT first */
    if(pskr) { pskrep_free(pskr); pskr=NULL; }
    atomic_store(&audio_running,0); pthread_join(audio_thread,NULL);
    if(audio_pcm){snd_pcm_drop(audio_pcm);snd_pcm_close(audio_pcm);}
    pthread_mutex_lock(&dec_mutex); for(int i=0;i<NCH;i++) if(chans[i].dec) { psk31_dec_free(chans[i].dec); chans[i].dec=NULL; chans[i].used=0; } pthread_mutex_unlock(&dec_mutex);
    if(wf_pixmap)XFreePixmap(dpy,wf_pixmap);
    
    free(waterfall);
    XFreeGC(dpy,gc); XDestroyWindow(dpy,win); XCloseDisplay(dpy);
    return 0;
}
