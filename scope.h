/* DigiPan Next - GPL-3.0-or-later, see LICENSE.
 * Where a symbol decision point is drawn on the phase scope. */
#ifndef SCOPE_H
#define SCOPE_H
#include <math.h>

/* (X,Y): decision point, a clean signal is at (+-1,0). S: side of the square frame in pixels.
   Returns the offset of the dot from the middle of the frame, y downwards. */
static inline void scope_offset(double X, double Y, int S, int *dx, int *dy) {
    int R=S/2-8;                                   /* radius of the circle = amplitude 1 */
    double m=hypot(X,Y), max=(double)(S/2-3)/R;    /* outliers stop just inside the frame, in their own direction */
    if(m>max) { X*=max/m; Y*=max/m; }
    *dx=(int)lrint(X*R); *dy=-(int)lrint(Y*R);
}
#endif
