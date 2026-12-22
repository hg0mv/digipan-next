/* DigiPan Next - Copyright (C) 2026 the DigiPan Next authors
 * GPL-3.0-or-later, see LICENSE.
 * xwin.c - Xlib subset on Win32/GDI (see xwin.h). Single threaded: everything is called from the UI thread. */
#include "xwin.h"
#include <math.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

typedef struct XWDrawable {
    HDC dc; HBITMAP bm, old; int w, h, is_window;
    int dirty, dx0, dy0, dx1, dy1;                 /* dirty rectangle (window back buffer only) */
} XWDrawable;
struct XWGC { unsigned long fg; };
struct XWDisplay {
    HINSTANCE inst; HWND hwnd; XWDrawable *back; HDC screen; HFONT font; XFontStruct fs;
    int min_w, min_h; XEvent q[512]; int qh, qt; int cw, ch; int mapped;
    int lbtn;
};
static Display *g_dpy;
static const char *CLS = "DigiPanNextWnd";

static void qpush(Display *d, const XEvent *e) {
    int n = (d->qt + 1) & 511;
    if (n == d->qh) return;                          /* queue full: drop */
    d->q[d->qt] = *e; d->qt = n;
}
static int qcount(Display *d) { return (d->qt - d->qh) & 511; }
static COLORREF cref(unsigned long v) { return RGB((v >> 16) & 255, (v >> 8) & 255, v & 255); }

static XWDrawable *drawable_new(Display *d, int w, int h, int is_window) {
    XWDrawable *p = calloc(1, sizeof *p); if (!p) return NULL;
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    p->w = w; p->h = h; p->is_window = is_window;
    p->dc = CreateCompatibleDC(d->screen);
    p->bm = CreateCompatibleBitmap(d->screen, w, h);
    p->old = SelectObject(p->dc, p->bm);
    SelectObject(p->dc, GetStockObject(DC_PEN)); SelectObject(p->dc, GetStockObject(DC_BRUSH));
    SelectObject(p->dc, d->font); SetBkMode(p->dc, TRANSPARENT); SetTextAlign(p->dc, TA_BASELINE | TA_LEFT);
    return p;
}
static void drawable_free(XWDrawable *p) {
    if (!p) return;
    SelectObject(p->dc, p->old); DeleteObject(p->bm); DeleteDC(p->dc); free(p);
}
static void touch(XWDrawable *p, int x, int y, int w, int h) {
    if (!p->is_window) return;
    int x1 = x + w, y1 = y + h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x1 > p->w) x1 = p->w;
    if (y1 > p->h) y1 = p->h;
    if (x1 <= x || y1 <= y) return;
    if (!p->dirty) { p->dirty = 1; p->dx0 = x; p->dy0 = y; p->dx1 = x1; p->dy1 = y1; return; }
    if (x < p->dx0) p->dx0 = x;
    if (y < p->dy0) p->dy0 = y;
    if (x1 > p->dx1) p->dx1 = x1;
    if (y1 > p->dy1) p->dy1 = y1;
}
static void present(Display *d) {
    XWDrawable *b = d->back;
    if (!b || !b->dirty || !d->hwnd) return;
    HDC hdc = GetDC(d->hwnd);
    BitBlt(hdc, b->dx0, b->dy0, b->dx1 - b->dx0, b->dy1 - b->dy0, b->dc, b->dx0, b->dy0, SRCCOPY);
    ReleaseDC(d->hwnd, hdc);
    b->dirty = 0;
}

static unsigned ks_state(void) {
    unsigned s = 0;
    if (GetKeyState(VK_SHIFT) & 0x8000) s |= ShiftMask;
    if (GetKeyState(VK_CONTROL) & 0x8000) s |= ControlMask;
    return s;
}
static void push_key(Display *d, KeySym ks, const char *chars, int n) {
    XEvent e; memset(&e, 0, sizeof e);
    e.xkey.type = KeyPress; e.xkey.state = ks_state(); e.xkey.ks = ks;
    if (n > 7) n = 7;
    memcpy(e.xkey.chars, chars, (size_t)n); e.xkey.nchars = n;
    qpush(d, &e);
}
static void push_button(Display *d, int type, int x, int y, unsigned button) {
    XEvent e; memset(&e, 0, sizeof e);
    e.xbutton.type = type; e.xbutton.x = x; e.xbutton.y = y; e.xbutton.button = button; e.xbutton.state = ks_state();
    qpush(d, &e);
}
static void push_expose(Display *d) { XEvent e; memset(&e, 0, sizeof e); e.xexpose.type = Expose; e.xexpose.count = 0; qpush(d, &e); }
static void push_configure(Display *d, int w, int h) {
    XEvent e; memset(&e, 0, sizeof e); e.xconfigure.type = ConfigureNotify; e.xconfigure.width = w; e.xconfigure.height = h; qpush(d, &e);
}

static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    Display *d = g_dpy;
    if (!d) return DefWindowProcA(h, m, wp, lp);
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC hdc = BeginPaint(h, &ps);
        if (d->back) BitBlt(hdc, ps.rcPaint.left, ps.rcPaint.top, ps.rcPaint.right - ps.rcPaint.left, ps.rcPaint.bottom - ps.rcPaint.top,
                            d->back->dc, ps.rcPaint.left, ps.rcPaint.top, SRCCOPY);
        EndPaint(h, &ps); return 0;
    }
    case WM_SIZE: {
        if (wp == SIZE_MINIMIZED) return 0;
        int w = LOWORD(lp), hh = HIWORD(lp);
        if (w < 1 || hh < 1) return 0;
        if (d->back && (w != d->back->w || hh != d->back->h)) {
            XWDrawable *nb = drawable_new(d, w, hh, 1);
            if (nb) {                                          /* keep the old picture until the program has redrawn */
                BitBlt(nb->dc, 0, 0, d->back->w, d->back->h, d->back->dc, 0, 0, SRCCOPY);
                drawable_free(d->back); d->back = nb;
            }
        }
        d->cw = w; d->ch = hh;
        if (d->mapped) push_configure(d, w, hh);
        return 0;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mm = (MINMAXINFO *)lp;
        if (d->min_w > 0) {
            RECT r = {0, 0, d->min_w, d->min_h}; AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
            mm->ptMinTrackSize.x = r.right - r.left; mm->ptMinTrackSize.y = r.bottom - r.top;
        }
        return 0;
    }
    case WM_CLOSE: {
        XEvent e; memset(&e, 0, sizeof e); e.xclient.type = ClientMessage; e.xclient.data.l[0] = 1; qpush(d, &e); return 0;
    }
    case WM_KEYDOWN: case WM_SYSKEYDOWN: {
        KeySym ks = 0; char c = 0;
        if (m == WM_SYSKEYDOWN && wp == VK_F4) break;                              /* Alt+F4: let Windows close the window */
        switch (wp) {
        case VK_ESCAPE: ks = XK_Escape; c = 27; break;
        case VK_RETURN: ks = XK_Return; c = '\r'; break;
        case VK_BACK: ks = XK_BackSpace; c = '\b'; break;
        case VK_TAB: ks = (GetKeyState(VK_SHIFT) & 0x8000) ? XK_ISO_Left_Tab : XK_Tab; c = '\t'; break;
        case VK_UP: ks = XK_Up; break;
        case VK_DOWN: ks = XK_Down; break;
        case VK_LEFT: ks = XK_Left; break;
        case VK_RIGHT: ks = XK_Right; break;
        case VK_PRIOR: ks = XK_Prior; break;
        case VK_NEXT: ks = XK_Next; break;
        case VK_HOME: ks = XK_Home; break;
        case VK_END: ks = XK_End; break;
        case VK_DELETE: ks = XK_Delete; break;
        default:
            if (wp >= VK_F1 && wp <= VK_F12) ks = XK_F1 + (wp - VK_F1);
            break;
        }
        if (ks) { push_key(d, ks, c ? &c : "", c ? 1 : 0); return 0; }
        break;                                                  /* printable keys arrive as WM_CHAR */
    }
    case WM_CHAR: {
        unsigned ch = (unsigned)wp;
        if (ch == 8 || ch == 9 || ch == 13 || ch == 27) return 0;            /* already sent from WM_KEYDOWN */
        if (ch < 32) { if (ks_state() & ControlMask) { char c2 = (char)(ch + 96); push_key(d, (KeySym)(unsigned char)c2, &c2, 1); } return 0; }
        if (ch > 255) return 0;                                              /* the program is Latin-1 / ASCII only */
        { char c = (char)ch; push_key(d, (KeySym)ch, &c, 1); }
        return 0;
    }
    case WM_LBUTTONDOWN: SetCapture(h); d->lbtn = 1; push_button(d, ButtonPress, (short)LOWORD(lp), (short)HIWORD(lp), 1); return 0;
    case WM_LBUTTONUP: if (d->lbtn) { ReleaseCapture(); d->lbtn = 0; } push_button(d, ButtonRelease, (short)LOWORD(lp), (short)HIWORD(lp), 1); return 0;
    case WM_MBUTTONDOWN: push_button(d, ButtonPress, (short)LOWORD(lp), (short)HIWORD(lp), 2); return 0;
    case WM_MBUTTONUP: push_button(d, ButtonRelease, (short)LOWORD(lp), (short)HIWORD(lp), 2); return 0;
    case WM_RBUTTONDOWN: push_button(d, ButtonPress, (short)LOWORD(lp), (short)HIWORD(lp), 3); return 0;
    case WM_RBUTTONUP: push_button(d, ButtonRelease, (short)LOWORD(lp), (short)HIWORD(lp), 3); return 0;
    case WM_MOUSEWHEEL: {
        POINT p = { (short)LOWORD(lp), (short)HIWORD(lp) }; ScreenToClient(h, &p);
        push_button(d, ButtonPress, p.x, p.y, ((short)HIWORD(wp)) > 0 ? 4 : 5); return 0;
    }
    case WM_MOUSEMOVE: {
        XEvent e; memset(&e, 0, sizeof e); e.xmotion.type = MotionNotify; e.xmotion.x = (short)LOWORD(lp); e.xmotion.y = (short)HIWORD(lp);
        e.xmotion.state = ks_state(); qpush(d, &e); return 0;
    }
    default: break;
    }
    return DefWindowProcA(h, m, wp, lp);
}

static void pump(Display *d, int wait) {
    MSG msg;
    if (wait && !qcount(d)) { if (GetMessageA(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageA(&msg); } }
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
}

Display *XOpenDisplay(const char *name) {
    (void)name;
    Display *d = calloc(1, sizeof *d); if (!d) return NULL;
    d->inst = GetModuleHandleA(NULL);
    d->screen = GetDC(NULL);
    WNDCLASSA wc; memset(&wc, 0, sizeof wc);
    wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW; wc.lpfnWndProc = wndproc; wc.hInstance = d->inst;
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW); wc.lpszClassName = CLS;
    wc.hIcon = LoadIconA(d->inst, "IDI_ICON1");
    wc.style &= ~(UINT)(CS_HREDRAW | CS_VREDRAW);       /* repaint from the back buffer, no full invalidation on resize */
    if (!RegisterClassA(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) { free(d); return NULL; }
    g_dpy = d;
    return d;
}
int XCloseDisplay(Display *d) { if (!d) return 0; drawable_free(d->back); if (d->hwnd) DestroyWindow(d->hwnd); g_dpy = NULL; free(d); return 0; }

Window XCreateSimpleWindow(Display *d, Window parent, int x, int y, unsigned w, unsigned h, unsigned bw, unsigned long fg, unsigned long bg) {
    (void)parent; (void)bw; (void)fg; (void)bg;
    RECT r = {0, 0, (LONG)w, (LONG)h}; AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    { RECT wa; if (SystemParametersInfoA(SPI_GETWORKAREA, 0, &wa, 0)) {                    /* do not open bigger than the screen */
        int fw = (r.right - r.left) - (int)w, fh = (r.bottom - r.top) - (int)h;
        int maxw = (wa.right - wa.left) - fw, maxh = (wa.bottom - wa.top) - fh;
        if ((int)w > maxw) w = (unsigned)maxw;
        if ((int)h > maxh) h = (unsigned)maxh;
        r.left = 0; r.top = 0; r.right = (LONG)w; r.bottom = (LONG)h; AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
        x = wa.left + 20; y = wa.top + 10; if (y + (r.bottom - r.top) > wa.bottom) y = wa.top; } }
    d->hwnd = CreateWindowExA(0, CLS, "", WS_OVERLAPPEDWINDOW, x, y, r.right - r.left, r.bottom - r.top, NULL, NULL, d->inst, NULL);
    if (!d->hwnd) return 0;
    d->cw = (int)w; d->ch = (int)h;
    d->back = drawable_new(d, (int)w, (int)h, 1);
    if (d->back) { SetDCBrushColor(d->back->dc, cref(bg)); PatBlt(d->back->dc, 0, 0, (int)w, (int)h, PATCOPY); }
    return (Window)d->back;
}
int XDestroyWindow(Display *d, Window w) { (void)w; if (d->hwnd) { DestroyWindow(d->hwnd); d->hwnd = NULL; } return 0; }
int XMapWindow(Display *d, Window w) {
    (void)w; ShowWindow(d->hwnd, SW_SHOW); UpdateWindow(d->hwnd);
    d->mapped = 1; push_configure(d, d->cw, d->ch); push_expose(d); return 0;
}
int XStoreName(Display *d, Window w, const char *name) { (void)w; SetWindowTextA(d->hwnd, name); return 0; }
int XSelectInput(Display *d, Window w, long mask) { (void)d; (void)w; (void)mask; return 0; }
void XSetWMNormalHints(Display *d, Window w, XSizeHints *h) { (void)w; if (h && (h->flags & PMinSize)) { d->min_w = h->min_width; d->min_h = h->min_height; } }
int XSetWMProtocols(Display *d, Window w, Atom *p, int n) { (void)d; (void)w; (void)p; (void)n; return 1; }
Atom XInternAtom(Display *d, const char *name, Bool only) { (void)d; (void)name; (void)only; return 1; }
XIOErrorHandler XSetIOErrorHandler(XIOErrorHandler h) { (void)h; return NULL; }
GC XCreateGC(Display *d, Drawable w, unsigned long mask, void *vals) { (void)d; (void)w; (void)mask; (void)vals; return calloc(1, sizeof(struct XWGC)); }
int XFreeGC(Display *d, GC gc) { (void)d; free(gc); return 0; }
GContext XGContextFromGC(GC gc) { return (GContext)gc; }
/* "fixed" is the 7x13 cell, any other name the 9x18 one (150 %). The back buffer gets the new font at once, pixmaps
 * created later pick it up; the program frees its old pixmaps when it changes the size. */
XFontStruct *XLoadQueryFont(Display *d, const char *name) {
    int big = strcmp(name, "fixed") != 0;
    HFONT f = CreateFontA(big ? -18 : -13, big ? 9 : 7, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                          CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, "Consolas");
    if (!f) return NULL;
    HFONT old = d->font; d->font = f;
    if (d->back) SelectObject(d->back->dc, f);
    if (old) DeleteObject(old);
    { HFONT o = SelectObject(d->screen, f); TEXTMETRICA tm; GetTextMetricsA(d->screen, &tm);
      d->fs.ascent = tm.tmAscent; d->fs.descent = tm.tmDescent; SelectObject(d->screen, o); }
    d->fs.fid = (XID)f;
    return &d->fs;
}
int XSetFont(Display *d, GC gc, XID fid) { (void)d; (void)gc; (void)fid; return 0; }
int XDisplayWidth(Display *d, int screen) { (void)d; (void)screen; return GetSystemMetrics(SM_CXSCREEN); }
int XDisplayHeight(Display *d, int screen) { (void)d; (void)screen; return GetSystemMetrics(SM_CYSCREEN); }
int XResizeWindow(Display *d, Window w, unsigned width, unsigned height) {
    (void)w; RECT r = {0, 0, (LONG)width, (LONG)height}; AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    SetWindowPos(d->hwnd, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
    return 0;
}
int XTextWidth(XFontStruct *f, const char *s, int n) {
    (void)f; Display *d = g_dpy; SIZE sz; HFONT o = SelectObject(d->screen, d->font);
    GetTextExtentPoint32A(d->screen, s, n, &sz); SelectObject(d->screen, o); return sz.cx;
}
int XAllocColor(Display *d, Colormap cm, XColor *c) {
    (void)d; (void)cm;
    c->pixel = ((unsigned long)(c->red >> 8) << 16) | ((unsigned long)(c->green >> 8) << 8) | (unsigned long)(c->blue >> 8); return 1;
}
int XSetForeground(Display *d, GC gc, unsigned long px) { (void)d; gc->fg = px; return 0; }

Pixmap XCreatePixmap(Display *d, Drawable parent, unsigned w, unsigned h, unsigned depth) { (void)parent; (void)depth; return (Pixmap)drawable_new(d, (int)w, (int)h, 0); }
int XFreePixmap(Display *d, Pixmap p) { (void)d; drawable_free((XWDrawable *)p); return 0; }

#define DR ((XWDrawable *)dr)
static void setcol(XWDrawable *p, unsigned long v) { COLORREF c = cref(v); SetDCPenColor(p->dc, c); SetDCBrushColor(p->dc, c); SetTextColor(p->dc, c); }
int XFillRectangle(Display *d, Drawable dr, GC gc, int x, int y, unsigned w, unsigned h) {
    (void)d; if (!dr) return 0; setcol(DR, gc->fg); PatBlt(DR->dc, x, y, (int)w, (int)h, PATCOPY); touch(DR, x, y, (int)w, (int)h); return 0;
}
int XDrawRectangle(Display *d, Drawable dr, GC gc, int x, int y, unsigned w, unsigned h) {
    (void)d; if (!dr) return 0; setcol(DR, gc->fg);
    int x2 = x + (int)w, y2 = y + (int)h;
    PatBlt(DR->dc, x, y, (int)w + 1, 1, PATCOPY); PatBlt(DR->dc, x, y2, (int)w + 1, 1, PATCOPY);
    PatBlt(DR->dc, x, y, 1, (int)h + 1, PATCOPY); PatBlt(DR->dc, x2, y, 1, (int)h + 1, PATCOPY);
    touch(DR, x, y, (int)w + 1, (int)h + 1); return 0;
}
int XDrawLine(Display *d, Drawable dr, GC gc, int x1, int y1, int x2, int y2) {
    (void)d; if (!dr) return 0; setcol(DR, gc->fg);
    if (y1 == y2) { int a = x1 < x2 ? x1 : x2, b = x1 < x2 ? x2 : x1; PatBlt(DR->dc, a, y1, b - a + 1, 1, PATCOPY); }
    else if (x1 == x2) { int a = y1 < y2 ? y1 : y2, b = y1 < y2 ? y2 : y1; PatBlt(DR->dc, x1, a, 1, b - a + 1, PATCOPY); }
    else { MoveToEx(DR->dc, x1, y1, NULL); LineTo(DR->dc, x2, y2); SetPixelV(DR->dc, x2, y2, cref(gc->fg)); }
    int lx = x1 < x2 ? x1 : x2, ly = y1 < y2 ? y1 : y2; touch(DR, lx, ly, abs(x2 - x1) + 1, abs(y2 - y1) + 1); return 0;
}
int XDrawPoint(Display *d, Drawable dr, GC gc, int x, int y) { (void)d; if (!dr) return 0; SetPixelV(DR->dc, x, y, cref(gc->fg)); touch(DR, x, y, 1, 1); return 0; }
static void arc_pts(int x, int y, int w, int h, int a1, int a2, int *xs, int *ys, int *xe, int *ye) {
    double cx = x + w / 2.0, cy = y + h / 2.0, s = (a1 / 64.0) * M_PI / 180.0, e = ((a1 + a2) / 64.0) * M_PI / 180.0;
    *xs = (int)lround(cx + 1000.0 * cos(s)); *ys = (int)lround(cy - 1000.0 * sin(s));
    *xe = (int)lround(cx + 1000.0 * cos(e)); *ye = (int)lround(cy - 1000.0 * sin(e));
}
int XFillArc(Display *d, Drawable dr, GC gc, int x, int y, unsigned w, unsigned h, int a1, int a2) {
    (void)d; if (!dr || !w || !h) return 0; setcol(DR, gc->fg);
    int xs, ys, xe, ye; arc_pts(x, y, (int)w, (int)h, a1, a2, &xs, &ys, &xe, &ye);
    Pie(DR->dc, x, y, x + (int)w, y + (int)h, xs, ys, xe, ye); touch(DR, x, y, (int)w + 1, (int)h + 1); return 0;
}
int XDrawArc(Display *d, Drawable dr, GC gc, int x, int y, unsigned w, unsigned h, int a1, int a2) {
    (void)d; if (!dr || !w || !h) return 0; setcol(DR, gc->fg);
    int xs, ys, xe, ye; arc_pts(x, y, (int)w, (int)h, a1, a2, &xs, &ys, &xe, &ye);
    Arc(DR->dc, x, y, x + (int)w + 1, y + (int)h + 1, xs, ys, xe, ye); touch(DR, x, y, (int)w + 2, (int)h + 2); return 0;
}
int XDrawString(Display *d, Drawable dr, GC gc, int x, int y, const char *s, int n) {
    (void)d; if (!dr || n <= 0) return 0; setcol(DR, gc->fg);
    TextOutA(DR->dc, x, y, s, n);
    touch(DR, x - 1, y - 20, n * 10 + 3, 28); return 0;
}
int XCopyArea(Display *d, Drawable src, Drawable dr, GC gc, int sx, int sy, unsigned w, unsigned h, int dx, int dy) {
    (void)d; (void)gc; if (!src || !dr) return 0;
    BitBlt(DR->dc, dx, dy, (int)w, (int)h, ((XWDrawable *)src)->dc, sx, sy, SRCCOPY); touch(DR, dx, dy, (int)w, (int)h); return 0;
}
XImage *XCreateImage(Display *d, Visual *v, unsigned depth, int format, int offset, char *data, unsigned w, unsigned h, int pad, int bpl) {
    (void)d; (void)v; (void)depth; (void)format; (void)offset; (void)pad;
    XImage *im = calloc(1, sizeof *im); if (!im) return NULL;
    im->width = (int)w; im->height = (int)h; im->bits_per_pixel = 32; im->bytes_per_line = bpl ? bpl : (int)w * 4; im->data = data; return im;
}
int XPutImage(Display *d, Drawable dr, GC gc, XImage *im, int sx, int sy, int dx, int dy, unsigned w, unsigned h) {
    (void)d; (void)gc; if (!dr || !im || !w || !h) return 0;
    BITMAPINFO bi; memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = im->bytes_per_line / 4; bi.bmiHeader.biHeight = -(LONG)h;   /* top-down */
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    /* start at row sy: a top-down DIB whose first row is image row sy and which is h rows high */
    SetDIBitsToDevice(DR->dc, dx, dy, w, h, sx, 0, 0, h, im->data + (size_t)sy * (size_t)im->bytes_per_line, &bi, DIB_RGB_COLORS);
    touch(DR, dx, dy, (int)w, (int)h); return 0;
}
int XDestroyImage(XImage *im) { if (im) { free(im->data); free(im); } return 0; }
int XFlush(Display *d) { pump(d, 0); present(d); return 0; }
int XPending(Display *d) { pump(d, 0); present(d); return qcount(d); }
int XNextEvent(Display *d, XEvent *e) {
    while (!qcount(d)) { present(d); pump(d, 1); }
    *e = d->q[d->qh]; d->qh = (d->qh + 1) & 511; return 0;
}
int XLookupString(XKeyEvent *e, char *buf, int n, KeySym *ks, XComposeStatus *st) {
    (void)st; if (ks) *ks = e->ks;
    int k = e->nchars < n ? e->nchars : n; if (k > 0) memcpy(buf, e->chars, (size_t)k); return k;
}
