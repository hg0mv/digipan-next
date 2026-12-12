/* DigiPan Next - Copyright (C) 2026 the DigiPan Next authors
 * GPL-3.0-or-later, see LICENSE.
 * winport.h - Windows helpers: child processes, folders, COM ports. */
#ifndef WINPORT_H
#define WINPORT_H
#include <stdio.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* popen()/pclose() for a GUI program: no console window, stderr discarded. cmd is a normal Windows command line. */
FILE *dp_popen(const char *cmd, const char *mode);
int dp_pclose(FILE *f);
/* Looks for "<base>.exe" next to our own exe first, then on PATH. Returns 1 and a full path, or 0. */
int wp_find_exe(const char *base, char *out, size_t n);
/* Start a program in the background (hidden); its stderr can be read from *errfd (a FILE*, may be NULL).
   The child dies with us. Returns an opaque process handle or NULL (errcode = GetLastError()). */
void *wp_spawn(const char *cmdline, FILE **errfp, unsigned long *errcode);
int wp_alive(void *proc, long *exit_code);
void wp_kill(void *proc);
/* "%APPDATA%\digipan" (created when mk) and the user's home folder */
void wp_config_dir(char *out, size_t n, int mk);
const char *wp_home(void);
/* serial ports that exist right now: "COM3", ... */
int wp_list_com(char names[][96], int max);
void wp_net_init(void);
/* serial port for PTT only: line 0 = RTS, 1 = DTR. The PTT line is low after opening; force_dtr/force_rts hold that line
   high (+V), never the PTT line. NULL on error (errcode = GetLastError()). */
void *wp_com_open(const char *port, int ptt_line, int force_dtr, int force_rts, unsigned long *errcode);
int wp_com_line(void *h, int line, int on);   /* 0 = ok */
void wp_com_close(void *h);
#ifdef __cplusplus
}
#endif
#endif
