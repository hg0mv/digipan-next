/* DigiPan Next - unit test of scope.h (make check). GPL-3.0-or-later. */
#include <stdio.h>
#include <stdlib.h>
#include "scope.h"

static int fails=0;
#define OK(cond) do { if(!(cond)) { fails++; if(fails<6) printf("FAIL line %d: %s (dx=%d dy=%d)\n",__LINE__,#cond,dx,dy); } } while(0)

int main(void) {
    const int S=84, R=S/2-8;
    int dx=0,dy=0;
    scope_offset(1,0,S,&dx,&dy);  OK(dx==R&&dy==0);      /* a clean signal sits on the circle */
    scope_offset(-1,0,S,&dx,&dy); OK(dx==-R&&dy==0);
    scope_offset(0,0.5,S,&dx,&dy); OK(dx==0&&dy==-R/2);
    /* any amplitude, any phase: the whole dot (up to 3x3 pixels) stays inside the frame lines */
    for(int a=0;a<360;a+=5) for(double m=0;m<1000;m=m*1.3+0.1) {
        double ph=a*3.14159265358979323846/180;
        scope_offset(m*cos(ph),m*sin(ph),S,&dx,&dy);
        OK(abs(dx)+1<S/2 && abs(dy)+1<S/2);
    }
    scope_offset(50,0,S,&dx,&dy); OK(dx>R&&dy==0);       /* a strong outlier still shows, outside the circle */
    scope_offset(30,30,S,&dx,&dy); OK(dx==-dy);          /* and keeps its phase */
    if(fails) { printf("scope: %d check(s) failed\n",fails); return 1; }
    printf("scope: all tests passed\n"); return 0;
}
