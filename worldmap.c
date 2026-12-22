/* DigiPan Next - GPL-3.0-or-later, see LICENSE.
 * Geometry and map data for the "who heard me" map. */
#include <math.h>
#include <string.h>
#include "worldmap.h"

#define WM_PI 3.14159265358979323846
#define RAD   (WM_PI/180.0)

static unsigned long le32(const unsigned char *p) { return (unsigned long)p[0]|((unsigned long)p[1]<<8)|((unsigned long)p[2]<<16)|((unsigned long)p[3]<<24); }
static int le16s(const unsigned char *p) { int v=p[0]|(p[1]<<8); return v>=32768?v-65536:v; }

int wm_next(const unsigned char *data, size_t len, size_t *pos, int *kind, int *n, const unsigned char **pts) {
    size_t at=*pos;
    if(at==0) { if(len<8||memcmp(data,"FT8M",4)!=0) return 0; at=8; }
    if(at+5>len) return 0;
    unsigned long cnt=le32(data+at+1);
    if(cnt>(len-at-5)/4) return 0;
    *kind=data[at]; *n=(int)cnt; *pts=data+at+5; *pos=at+5+cnt*4;
    return 1;
}
void wm_point(const unsigned char *pts, int i, double *lat, double *lon) {
    *lon=le16s(pts+4*(size_t)i)/100.0; *lat=le16s(pts+4*(size_t)i+2)/100.0;
}
static double wrap180(double d) { while(d>180) d-=360; while(d<-180) d+=360; return d; }

void wm_project(int world, double lat0, double lon0, double lat, double lon, double *x, double *y) {
    if(world) { *x=wrap180(lon-lon0)*RAD; *y=(lat-lat0)*RAD; return; }
    double p0=lat0*RAD, p=lat*RAD, dl=(lon-lon0)*RAD;
    double xr=cos(p)*sin(dl), yr=cos(p0)*sin(p)-sin(p0)*cos(p)*cos(dl);
    double cosc=sin(p0)*sin(p)+cos(p0)*cos(p)*cos(dl), h=hypot(xr,yr);
    if(h<1e-12) { *x=0; *y=cosc>0?0:WM_PI; return; }        /* home, or its antipode */
    double c=atan2(h,cosc);
    *x=xr*c/h; *y=yr*c/h;
}
double wm_bearing(double lat0, double lon0, double lat, double lon) {
    double p0=lat0*RAD, p=lat*RAD, dl=(lon-lon0)*RAD;
    double b=atan2(sin(dl)*cos(p),cos(p0)*sin(p)-sin(p0)*cos(p)*cos(dl))/RAD;
    return b<0?b+360:b;
}
/* Liang-Barsky */
int wm_clip(double *x1, double *y1, double *x2, double *y2, double xmin, double ymin, double xmax, double ymax) {
    double dx=*x2-*x1, dy=*y2-*y1, t0=0, t1=1;
    double p[4]={-dx,dx,-dy,dy}, q[4]={*x1-xmin,xmax-*x1,*y1-ymin,ymax-*y1};
    for(int i=0;i<4;i++) {
        if(p[i]==0) { if(q[i]<0) return 0; continue; }
        double r=q[i]/p[i];
        if(p[i]<0) { if(r>t1) return 0; if(r>t0) t0=r; }
        else       { if(r<t0) return 0; if(r<t1) t1=r; }
    }
    double ax=*x1, ay=*y1;
    *x1=ax+t0*dx; *y1=ay+t0*dy; *x2=ax+t1*dx; *y2=ay+t1*dy;
    return 1;
}
