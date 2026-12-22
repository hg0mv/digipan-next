/* DigiPan Next - Copyright (C) 2026 the DigiPan Next authors
 * GPL-3.0-or-later, see LICENSE.
 *
 * xwin.h - the small part of Xlib that DigiPan Next uses, implemented on top of Win32/GDI.
 * Only included in the Windows build, so that the UI source stays one file for Linux and Windows.
 */
#ifndef XWIN_H
#define XWIN_H
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdint.h>

typedef struct XWDisplay Display;
typedef uintptr_t XID;
typedef XID Window, Pixmap, Drawable, Colormap, Atom, KeySym, GContext;
typedef struct XWGC *GC;
typedef void Visual;
typedef int Bool;
typedef unsigned long Time;
#define True 1
#define False 0
#define None 0L
#define NoSymbol 0L

typedef struct { unsigned long pixel; unsigned short red, green, blue; char flags; char pad; } XColor;
#define DoRed 1
#define DoGreen 2
#define DoBlue 4

typedef struct { int dummy; } XComposeStatus;
typedef struct { int ascent, descent; XID fid; } XFontStruct;

typedef struct { int type; int count; } XExposeEvent;
typedef struct { int type; struct { long l[5]; } data; } XClientMessageEvent;
typedef struct { int type; int x, y, width, height; } XConfigureEvent;
typedef struct { int type; unsigned state; unsigned keycode; KeySym ks; char chars[8]; int nchars; } XKeyEvent;
typedef struct { int type; int x, y; unsigned state; unsigned button; } XButtonEvent;
typedef struct { int type; int x, y; unsigned state; } XMotionEvent;
typedef union {
    int type;
    XExposeEvent xexpose; XClientMessageEvent xclient; XConfigureEvent xconfigure;
    XKeyEvent xkey; XButtonEvent xbutton; XMotionEvent xmotion;
} XEvent;

#define KeyPress 2
#define ButtonPress 4
#define ButtonRelease 5
#define MotionNotify 6
#define Expose 12
#define ConfigureNotify 22
#define ClientMessage 33

#define KeyPressMask 1L
#define ButtonPressMask 4L
#define ButtonReleaseMask 8L
#define PointerMotionMask 64L
#define ExposureMask 32768L
#define StructureNotifyMask 131072L
#define ShiftMask 1
#define ControlMask 4

typedef struct { long flags; int min_width, min_height; } XSizeHints;
#define PMinSize 16L

typedef struct XWImage { int width, height, bits_per_pixel, bytes_per_line; char *data; } XImage;
#define ZPixmap 2

#define XK_BackSpace 0xff08
#define XK_Tab 0xff09
#define XK_Return 0xff0d
#define XK_Escape 0xff1b
#define XK_Left 0xff51
#define XK_Up 0xff52
#define XK_Right 0xff53
#define XK_Down 0xff54
#define XK_Prior 0xff55
#define XK_Next 0xff56
#define XK_KP_Enter 0xff8d
#define XK_Home 0xff50
#define XK_End 0xff57
#define XK_Delete 0xffff
#define XK_KP_Home 0xff95
#define XK_KP_Left 0xff96
#define XK_KP_Right 0xff98
#define XK_KP_End 0xff9c
#define XK_KP_Delete 0xff9f
#define XK_F1 0xffbe
#define XK_ISO_Left_Tab 0xfe20
#define XK_q 0x71

#define DefaultScreen(d) 0
#define RootWindow(d,s) ((Window)0)
#define WhitePixel(d,s) 0xffffffUL
#define BlackPixel(d,s) 0UL
#define DefaultColormap(d,s) ((Colormap)0)
#define DefaultDepth(d,s) 24
#define DefaultVisual(d,s) ((Visual*)0)

Display *XOpenDisplay(const char *name);
int XCloseDisplay(Display *d);
Window XCreateSimpleWindow(Display *d, Window parent, int x, int y, unsigned w, unsigned h, unsigned bw, unsigned long fg, unsigned long bg);
int XDestroyWindow(Display *d, Window w);
int XMapWindow(Display *d, Window w);
int XStoreName(Display *d, Window w, const char *name);
int XSelectInput(Display *d, Window w, long mask);
void XSetWMNormalHints(Display *d, Window w, XSizeHints *h);
int XSetWMProtocols(Display *d, Window w, Atom *p, int n);
Atom XInternAtom(Display *d, const char *name, Bool only);
typedef int (*XIOErrorHandler)(Display *);
XIOErrorHandler XSetIOErrorHandler(XIOErrorHandler h);
GC XCreateGC(Display *d, Drawable w, unsigned long mask, void *vals);
int XFreeGC(Display *d, GC gc);
GContext XGContextFromGC(GC gc);
XFontStruct *XLoadQueryFont(Display *d, const char *name);
int XSetFont(Display *d, GC gc, XID fid);
int XResizeWindow(Display *d, Window w, unsigned width, unsigned height);
int XDisplayWidth(Display *d, int screen);
int XDisplayHeight(Display *d, int screen);
#define DisplayWidth(d,s) XDisplayWidth((d),(s))
#define DisplayHeight(d,s) XDisplayHeight((d),(s))
int XTextWidth(XFontStruct *f, const char *s, int n);
int XAllocColor(Display *d, Colormap cm, XColor *c);
int XSetForeground(Display *d, GC gc, unsigned long px);
Pixmap XCreatePixmap(Display *d, Drawable parent, unsigned w, unsigned h, unsigned depth);
int XFreePixmap(Display *d, Pixmap p);
int XFillRectangle(Display *d, Drawable dr, GC gc, int x, int y, unsigned w, unsigned h);
int XDrawRectangle(Display *d, Drawable dr, GC gc, int x, int y, unsigned w, unsigned h);
int XDrawLine(Display *d, Drawable dr, GC gc, int x1, int y1, int x2, int y2);
int XDrawPoint(Display *d, Drawable dr, GC gc, int x, int y);
int XFillArc(Display *d, Drawable dr, GC gc, int x, int y, unsigned w, unsigned h, int a1, int a2);
int XDrawArc(Display *d, Drawable dr, GC gc, int x, int y, unsigned w, unsigned h, int a1, int a2);
int XDrawString(Display *d, Drawable dr, GC gc, int x, int y, const char *s, int n);
int XCopyArea(Display *d, Drawable src, Drawable dst, GC gc, int sx, int sy, unsigned w, unsigned h, int dx, int dy);
XImage *XCreateImage(Display *d, Visual *v, unsigned depth, int format, int offset, char *data, unsigned w, unsigned h, int pad, int bpl);
int XPutImage(Display *d, Drawable dr, GC gc, XImage *im, int sx, int sy, int dx, int dy, unsigned w, unsigned h);
int XDestroyImage(XImage *im);
int XFlush(Display *d);
int XPending(Display *d);
int XNextEvent(Display *d, XEvent *e);
int XLookupString(XKeyEvent *e, char *buf, int n, KeySym *ks, XComposeStatus *st);
#endif
