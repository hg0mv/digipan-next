/* DigiPan Next - Copyright (C) 2026 the DigiPan Next authors
 * GPL-3.0-or-later, see LICENSE.
 *
 * uiscale.h - draws the whole user interface at 100 % or 150 %.
 * The program lays out and hit-tests in logical pixels; only the Xlib calls below translate them to screen pixels.
 * The fonts have 6 and 9 pixel wide cells, so a text takes the same logical width at both sizes.
 * Include it after the Xlib headers; from then on the X drawing functions take logical coordinates.
 */
#ifndef UISCALE_H
#define UISCALE_H

static int ui_z=2;                                      /* screen pixels per 2 logical pixels: 2 = 100 %, 3 = 150 % */
static Drawable ui_buf=0; static int ui_ox=0, ui_oy=0;  /* off-screen buffer in use and its logical origin */

static XFontStruct *ui_fs=NULL;                          /* the font selected for the current size */
static void ui_set_font(Display *p,GC g) {
    XFontStruct *f=XLoadQueryFont(p,ui_z==3?"-misc-fixed-medium-r-normal--18-120-100-100-c-90-iso8859-1":"fixed");
    if(!f&&ui_z==3) f=XLoadQueryFont(p,"9x18");
    if(!f) { ui_z=2; f=XLoadQueryFont(p,"fixed"); }      /* no large font on this X server: stay at 100 % */
    if(f) { XSetFont(p,g,f->fid); ui_fs=f; }
}

static int ui_div(int a,int b) { return a>=0?a/b:-((-a+b-1)/b); }
static int ui_s(int v)   { return ui_div(v*ui_z,2); }                  /* logical -> screen */
static int ui_u(int p)   { return ui_div(p*2+1,ui_z); }                /* screen -> logical (mouse) */
static int ui_uw(int p)  { return ui_div(p*2+ui_z-1,ui_z); }           /* screen -> logical (window size, rounded up) */
/* inside a buffer the rounding must match the one on the window, or a partial redraw shifts by a pixel */
static int ui_x(Drawable d,int x) { return d==ui_buf&&ui_buf?ui_s(x+ui_ox)-ui_s(ui_ox):ui_s(x); }
static int ui_y(Drawable d,int y) { return d==ui_buf&&ui_buf?ui_s(y+ui_oy)-ui_s(ui_oy):ui_s(y); }

static void ui_FillRectangle(Display *p,Drawable d,GC g,int x,int y,int w,int h) {
    int x0=ui_x(d,x), y0=ui_y(d,y);
    XFillRectangle(p,d,g,x0,y0,(unsigned)(ui_x(d,x+w)-x0),(unsigned)(ui_y(d,y+h)-y0));
}
static void ui_DrawRectangle(Display *p,Drawable d,GC g,int x,int y,int w,int h) {
    int x0=ui_x(d,x), y0=ui_y(d,y);
    XDrawRectangle(p,d,g,x0,y0,(unsigned)(ui_x(d,x+w+1)-1-x0),(unsigned)(ui_y(d,y+h+1)-1-y0));
}
static void ui_DrawLine(Display *p,Drawable d,GC g,int x1,int y1,int x2,int y2) {
    if(y1==y2)      XDrawLine(p,d,g,ui_x(d,x1<x2?x1:x2),ui_y(d,y1),ui_x(d,(x1<x2?x2:x1)+1)-1,ui_y(d,y1));
    else if(x1==x2) XDrawLine(p,d,g,ui_x(d,x1),ui_y(d,y1<y2?y1:y2),ui_x(d,x1),ui_y(d,(y1<y2?y2:y1)+1)-1);
    else            XDrawLine(p,d,g,ui_x(d,x1),ui_y(d,y1),ui_x(d,x2),ui_y(d,y2));
}
static void ui_FillArc(Display *p,Drawable d,GC g,int x,int y,int w,int h,int a1,int a2) {
    int x0=ui_x(d,x), y0=ui_y(d,y);
    XFillArc(p,d,g,x0,y0,(unsigned)(ui_x(d,x+w)-x0),(unsigned)(ui_y(d,y+h)-y0),a1,a2);
}
static void ui_DrawArc(Display *p,Drawable d,GC g,int x,int y,int w,int h,int a1,int a2) {
    int x0=ui_x(d,x), y0=ui_y(d,y);
    XDrawArc(p,d,g,x0,y0,(unsigned)(ui_x(d,x+w)-x0),(unsigned)(ui_y(d,y+h)-y0),a1,a2);
}
static void ui_DrawPoint(Display *p,Drawable d,GC g,int x,int y) { ui_FillRectangle(p,d,g,x,y,1,1); }
static void ui_DrawString(Display *p,Drawable d,GC g,int x,int y,const char *s,int n) { XDrawString(p,d,g,ui_x(d,x),ui_y(d,y),s,n); }
static Pixmap ui_CreatePixmap(Display *p,Drawable parent,int w,int h,int depth) {
    return XCreatePixmap(p,parent,(unsigned)(ui_s(w)+1),(unsigned)(ui_s(h)+1),(unsigned)depth);
}
static void ui_CopyArea(Display *p,Drawable src,Drawable d,GC g,int sx,int sy,int w,int h,int dx,int dy) {
    int x0=ui_x(d,dx), y0=ui_y(d,dy);
    XCopyArea(p,src,d,g,ui_x(src,sx),ui_y(src,sy),(unsigned)(ui_x(d,dx+w)-x0),(unsigned)(ui_y(d,dy+h)-y0),x0,y0);
}
static int ui_TextWidth(XFontStruct *f,const char *s,int n) { return ui_uw(XTextWidth(f,s,n)); }

#define XFillRectangle(...) ui_FillRectangle(__VA_ARGS__)
#define XDrawRectangle(...) ui_DrawRectangle(__VA_ARGS__)
#define XDrawLine(...)      ui_DrawLine(__VA_ARGS__)
#define XFillArc(...)       ui_FillArc(__VA_ARGS__)
#define XDrawArc(...)       ui_DrawArc(__VA_ARGS__)
#define XDrawPoint(...)     ui_DrawPoint(__VA_ARGS__)
#define XDrawString(...)    ui_DrawString(__VA_ARGS__)
#define XCreatePixmap(...)  ui_CreatePixmap(__VA_ARGS__)
#define XCopyArea(...)      ui_CopyArea(__VA_ARGS__)
#define XTextWidth(...)     ui_TextWidth(__VA_ARGS__)
#endif
