/* DigiPan Next - Copyright (C) 2026 the DigiPan Next authors
 * GPL-3.0-or-later, see LICENSE.
 * winport.c - Windows helpers, see winport.h. */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "winport.h"

static HANDLE g_job;
static void job_init(void) {
    if (g_job) return;
    g_job = CreateJobObjectA(NULL, NULL);
    if (g_job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li; memset(&li, 0, sizeof li);
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &li, sizeof li);
    }
}
void wp_net_init(void) { static int done; if (!done) { WSADATA w; WSAStartup(MAKEWORD(2, 2), &w); done = 1; } }

static HANDLE open_nul(SECURITY_ATTRIBUTES *sa) {
    return CreateFileA("NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, sa, OPEN_EXISTING, 0, NULL);
}
/* common start: stdout -> NUL or pipe, stderr -> NUL or pipe */
static HANDLE start_proc(const char *cmd, int stdout_pipe, int stderr_pipe, HANDLE *rd, int in_job, unsigned long *err) {
    SECURITY_ATTRIBUTES sa; sa.nLength = sizeof sa; sa.lpSecurityDescriptor = NULL; sa.bInheritHandle = TRUE;
    HANDLE pr = NULL, pw = NULL, nul = open_nul(&sa);
    if (stdout_pipe || stderr_pipe) {
        if (!CreatePipe(&pr, &pw, &sa, 0)) { if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul); if (err) *err = GetLastError(); return NULL; }
        SetHandleInformation(pr, HANDLE_FLAG_INHERIT, 0);
    }
    STARTUPINFOA si; memset(&si, 0, sizeof si); si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
    si.hStdInput = nul; si.hStdOutput = stdout_pipe ? pw : nul; si.hStdError = stderr_pipe ? pw : nul;
    PROCESS_INFORMATION pi; char *c = _strdup(cmd);
    DWORD flags = CREATE_NO_WINDOW | (in_job ? CREATE_SUSPENDED | CREATE_BREAKAWAY_FROM_JOB : 0);
    BOOL ok = c && CreateProcessA(NULL, c, NULL, NULL, TRUE, flags, NULL, NULL, &si, &pi);
    if (!ok && in_job) {                                    /* we may already live in a job that forbids breakaway */
        flags = CREATE_NO_WINDOW | CREATE_SUSPENDED; ok = c && CreateProcessA(NULL, c, NULL, NULL, TRUE, flags, NULL, NULL, &si, &pi);
    }
    if (!ok && err) *err = GetLastError();
    free(c);
    if (pw) CloseHandle(pw);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) { if (pr) CloseHandle(pr); return NULL; }
    if (in_job) { job_init(); if (g_job) AssignProcessToJobObject(g_job, pi.hProcess); ResumeThread(pi.hThread); }
    CloseHandle(pi.hThread);
    if (rd) *rd = pr; else if (pr) CloseHandle(pr);
    return pi.hProcess;
}

static struct { FILE *f; HANDLE proc; } g_pp[16];
FILE *dp_popen(const char *cmd, const char *mode) {
    (void)mode; HANDLE rd = NULL; unsigned long e = 0;
    HANDLE p = start_proc(cmd, 1, 0, &rd, 0, &e); if (!p) return NULL;
    int fd = _open_osfhandle((intptr_t)rd, _O_RDONLY | _O_BINARY); FILE *f = fd >= 0 ? _fdopen(fd, "rb") : NULL;
    if (!f) { TerminateProcess(p, 1); CloseHandle(p); return NULL; }
    for (int i = 0; i < 16; i++) if (!g_pp[i].f) { g_pp[i].f = f; g_pp[i].proc = p; break; }
    return f;
}
int dp_pclose(FILE *f) {
    HANDLE p = NULL; for (int i = 0; i < 16; i++) if (g_pp[i].f == f) { p = g_pp[i].proc; g_pp[i].f = NULL; }
    fclose(f);
    DWORD code = 1;
    if (p) { if (WaitForSingleObject(p, 3000) == WAIT_TIMEOUT) TerminateProcess(p, 1); GetExitCodeProcess(p, &code); CloseHandle(p); }
    return (int)code;
}
void *wp_spawn(const char *cmdline, FILE **errfp, unsigned long *errcode) {
    HANDLE rd = NULL; HANDLE p = start_proc(cmdline, 0, errfp != NULL, errfp ? &rd : NULL, 1, errcode); if (!p) return NULL;
    if (errfp) { int fd = rd ? _open_osfhandle((intptr_t)rd, _O_RDONLY | _O_BINARY) : -1; *errfp = fd >= 0 ? _fdopen(fd, "rb") : NULL; }
    return p;
}
int wp_alive(void *proc, long *exit_code) {
    DWORD c = 0; if (!GetExitCodeProcess((HANDLE)proc, &c)) return 0;
    if (c == STILL_ACTIVE) return 1;
    if (exit_code) *exit_code = (long)c;
    return 0;
}
void wp_kill(void *proc) { if (!proc) return; TerminateProcess((HANDLE)proc, 0); WaitForSingleObject((HANDLE)proc, 1500); CloseHandle((HANDLE)proc); }

int wp_find_exe(const char *base, char *out, size_t n) {
    char me[MAX_PATH]; DWORD l = GetModuleFileNameA(NULL, me, sizeof me);
    if (l > 0 && l < sizeof me) {
        char *s = strrchr(me, '\\'); if (s) { *s = 0;
            const char *sub[] = {"", "\\hamlib\\bin", "\\bin"};
            for (int i = 0; i < 3; i++) { char p[MAX_PATH + 40]; snprintf(p, sizeof p, "%s%s\\%s.exe", me, sub[i], base);
                if (GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES) { snprintf(out, n, "%s", p); return 1; } } }
    }
    char nm[64], found[MAX_PATH]; snprintf(nm, sizeof nm, "%s.exe", base);
    if (SearchPathA(NULL, nm, NULL, sizeof found, found, NULL)) { snprintf(out, n, "%s", found); return 1; }
    return 0;
}
const char *wp_home(void) {
    static char h[MAX_PATH];
    const char *e = getenv("USERPROFILE"); if (!e || !*e) e = getenv("HOME");
    if (!e || !*e) e = ".";
    snprintf(h, sizeof h, "%s", e); return h;
}
void wp_config_dir(char *out, size_t n, int mk) {
    const char *a = getenv("APPDATA"); char base[MAX_PATH];
    if (a && *a) snprintf(base, sizeof base, "%s", a); else snprintf(base, sizeof base, "%s", wp_home());
    snprintf(out, n, "%s\\digipan", base);
    if (mk) CreateDirectoryA(out, NULL);
}
int wp_list_com(char names[][96], int max) {
    int k = 0;
    for (int i = 1; i <= 64 && k < max; i++) {
        char p[32]; snprintf(p, sizeof p, "\\\\.\\COM%d", i);
        HANDLE h = CreateFileA(p, 0, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (h != INVALID_HANDLE_VALUE) { CloseHandle(h); snprintf(names[k++], 96, "COM%d", i); }
        else if (GetLastError() == ERROR_ACCESS_DENIED) snprintf(names[k++], 96, "COM%d", i);   /* exists, in use by another program */
    }
    return k;
}
/* Serial port used only for PTT (no CAT): the PTT line goes low at once (opening the port can raise it), lines asked
   for are held high (+V). Line 0 = RTS, 1 = DTR. */
void *wp_com_open(const char *port, int ptt_line, int force_dtr, int force_rts, unsigned long *err) {
    char p[128];
    if (!strncmp(port, "\\\\.\\", 4)) snprintf(p, sizeof p, "%s", port); else snprintf(p, sizeof p, "\\\\.\\%s", port);
    HANDLE h = CreateFileA(p, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) { if (err) *err = GetLastError(); return NULL; }
    EscapeCommFunction(h, ptt_line ? CLRDTR : CLRRTS);
    DCB d; memset(&d, 0, sizeof d); d.DCBlength = sizeof d;
    if (GetCommState(h, &d)) {
        d.fOutxCtsFlow = FALSE; d.fOutxDsrFlow = FALSE; d.fDsrSensitivity = FALSE;
        if (ptt_line == 1) d.fDtrControl = DTR_CONTROL_DISABLE; else if (force_dtr) d.fDtrControl = DTR_CONTROL_ENABLE;
        if (ptt_line == 0) d.fRtsControl = RTS_CONTROL_DISABLE; else if (force_rts) d.fRtsControl = RTS_CONTROL_ENABLE;
        SetCommState(h, &d);
    }
    EscapeCommFunction(h, ptt_line ? CLRDTR : CLRRTS);
    if (force_dtr && ptt_line != 1) EscapeCommFunction(h, SETDTR);
    if (force_rts && ptt_line != 0) EscapeCommFunction(h, SETRTS);
    return h;
}
int wp_com_line(void *h, int line, int on) {
    if (!h) return -1;
    return EscapeCommFunction((HANDLE)h, line ? (on ? SETDTR : CLRDTR) : (on ? SETRTS : CLRRTS)) ? 0 : -1;
}
void wp_com_close(void *h) { if (h) CloseHandle((HANDLE)h); }
