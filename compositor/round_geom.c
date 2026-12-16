/* fl-wm: rounded bottom corners as rectangles (round_geom.h) */
#include "round_geom.h"

#include <math.h>

int round_inset(int r, int i) {
	if (r <= 0 || i < 0 || i >= r) return 0;
	/* the centre of the arc is r rows above the bottom; row i's centre is
	 * i + 0.5 rows below it */
	double dy = i + 0.5;
	double dx = sqrt((double)r * r - dy * dy);
	int inset = (int)lround(r - dx);
	return inset < 0 ? 0 : inset > r ? r : inset;
}

int round_strips(int w, int h, int r, struct round_strip *out, int max) {
	if (r < 0) r = 0;
	if (r > ROUND_MAX_RADIUS) r = ROUND_MAX_RADIUS;
	if (2 * r >= w || 2 * r >= h) r = 0;
	int n = 0;
	if (w <= 0 || h <= 0 || max <= 0) return 0;
	out[n++] = (struct round_strip){0, 0, w, h - r};
	for (int i = 0; i < r && n < max; i++) {
		int in = round_inset(r, i);
		out[n++] = (struct round_strip){in, h - r + i, w - 2 * in, 1};
	}
	return n;
}
