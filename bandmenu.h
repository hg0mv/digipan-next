/* DigiPan Next - the Band menu: usual BPSK31 dial frequencies (USB, IARU Region 1) and the menu geometry. GPL-3.0-or-later. */
#ifndef BANDMENU_H
#define BANDMENU_H
#define BAND_N 10
#define BM_W 170
#define BM_ROW 23
#define BM_Y 30                                  /* top of the menu: just under the title strip button */
static const struct { const char *name; long hz; } bands[BAND_N]={
    {"160m",1838000},{"80m",3580000},{"40m",7040000},{"30m",10142000},{"20m",14070000},
    {"17m",18100000},{"15m",21070000},{"12m",24920000},{"10m",28120000},{"6m",50290000}};
static inline int band_menu_h(void) { return BAND_N*BM_ROW+8; }
/* Row under the point (x,y) of a menu whose left edge is mx, or -1. */
static inline int band_row(int x,int y,int mx) {
    if(x<mx||x>=mx+BM_W||y<BM_Y+4||y>=BM_Y+4+BAND_N*BM_ROW) return -1;
    return (y-BM_Y-4)/BM_ROW;
}
#endif
