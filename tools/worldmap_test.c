/* DigiPan Next - unit test of worldmap.c (make check). GPL-3.0-or-later. */
#include <math.h>
#include <stdio.h>
#include "worldmap.h"

static int fails=0;
#define OK(cond) do { if(!(cond)) { fails++; printf("FAIL line %d: %s\n",__LINE__,#cond); } } while(0)
#define NEAR(a,b) OK(fabs((a)-(b))<1e-6)
#define R (3.14159265358979323846/180.0)

int main(void) {
    double x,y;
    wm_project(0,47,19,47,19,&x,&y); NEAR(x,0); NEAR(y,0);
    wm_project(0,47,19,57,19,&x,&y); NEAR(x,0); NEAR(y,10*R);
    wm_project(0,0,0,0,90,&x,&y); NEAR(x,90*R); NEAR(y,0);
    wm_project(0,0,0,0,180,&x,&y); OK(fabs(hypot(x,y)-180*R)<1e-6);   /* antipode: no NaN */
    wm_project(1,47,19,57,29,&x,&y); NEAR(x,10*R); NEAR(y,10*R);
    wm_project(1,0,170,0,-170,&x,&y); NEAR(x,20*R);                   /* shortest way round */
    NEAR(wm_bearing(47,19,57,19),0); NEAR(wm_bearing(0,0,0,10),90); NEAR(wm_bearing(0,0,0,-10),270);

    double a=1,b=1,c=2,d=2; OK(wm_clip(&a,&b,&c,&d,0,0,10,10)); NEAR(a,1); NEAR(d,2);
    a=-5; b=5; c=15; d=5; OK(wm_clip(&a,&b,&c,&d,0,0,10,10)); NEAR(a,0); NEAR(c,10); NEAR(b,5);
    a=-5; b=-5; c=-1; d=20; OK(!wm_clip(&a,&b,&c,&d,0,0,10,10));
    a=-1e9; b=5; c=1e9; d=5; OK(wm_clip(&a,&b,&c,&d,0,0,10,10)); NEAR(a,0); NEAR(c,10);

    size_t pos=0; int kind,n,rings=0; long points=0,borders=0; const unsigned char *p;
    while(wm_next(world_data,world_len,&pos,&kind,&n,&p)) {
        rings++; points+=n; if(kind==1) borders++;
        for(int i=0;i<n;i++) { double la,lo; wm_point(p,i,&la,&lo); if(fabs(la)>90||fabs(lo)>180) { OK(0); i=n; } }
    }
    OK(pos==world_len); OK(rings>1000); OK(points>30000); OK(borders>100);
    pos=0; OK(!wm_next(world_data,20,&pos,&kind,&n,&p)||pos<=20);      /* truncated data is not read past the end */

    if(fails) { printf("worldmap: %d test(s) failed\n",fails); return 1; }
    printf("worldmap: all tests passed\n"); return 0;
}
