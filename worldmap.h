/* DigiPan Next - GPL-3.0-or-later, see LICENSE.
 * Geometry and map data for the "who heard me" map. No X11 here. */
#ifndef WORLDMAP_H
#define WORLDMAP_H
#include <stddef.h>

extern const unsigned char world_data[];   /* "FT8M", ring count, rings (see tools/make_world_data.py) */
extern const size_t world_len;

/* Ring iterator: set *pos = 0 first. Returns 1 and the next ring (kind 0 = coast, 1 = border), 0 at the end or on bad data. */
int wm_next(const unsigned char *data, size_t len, size_t *pos, int *kind, int *n, const unsigned char **pts);
void wm_point(const unsigned char *pts, int i, double *lat, double *lon);   /* degrees */
/* Projects to the map plane, unit = radian, x east, y north. world=0: azimuthal equidistant centred on (lat0,lon0);
   world=1: plain lon/lat with lon0 in the middle. */
void wm_project(int world, double lat0, double lon0, double lat, double lon, double *x, double *y);
double wm_bearing(double lat0, double lon0, double lat, double lon);        /* degrees 0..360 */
/* Clips a segment to a box; returns 0 if nothing of it is inside. */
int wm_clip(double *x1, double *y1, double *x2, double *y2, double xmin, double ymin, double xmax, double ymax);
#endif
