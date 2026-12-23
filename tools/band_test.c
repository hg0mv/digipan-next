/* DigiPan Next - unit test of bandmenu.h (make check). GPL-3.0-or-later. */
#include <stdio.h>
#include <string.h>
#include "bandmenu.h"

static int fails=0;
#define OK(cond) do { if(!(cond)) { fails++; printf("FAIL line %d: %s\n",__LINE__,#cond); } } while(0)

int main(void) {
    static const char *names[]={"160m","80m","40m","30m","20m","17m","15m","12m","10m","6m"};
    static const long hz[]={1838000,3580000,7040000,10142000,14070000,18100000,21070000,24920000,28120000,50290000};
    OK(BAND_N==10);
    for(int i=0;i<10;i++) OK(!strcmp(bands[i].name,names[i])&&bands[i].hz==hz[i]);
    OK(band_row(100,BM_Y+4,100)==0);
    OK(band_row(100+BM_W-1,BM_Y+4+10*BM_ROW-1,100)==9);
    OK(band_row(99,BM_Y+4,100)==-1);
    OK(band_row(100+BM_W,BM_Y+4,100)==-1);
    OK(band_row(100,BM_Y+3,100)==-1);
    OK(band_row(100,BM_Y+4+10*BM_ROW,100)==-1);
    OK(band_menu_h()==10*BM_ROW+8);
    if(fails) { printf("band: %d check(s) failed\n",fails); return 1; }
    printf("band: all tests passed\n"); return 0;
}
