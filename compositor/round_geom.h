/* fl-wm: the shape of a window with rounded bottom corners as rectangles
 * (round.c), without wlroots (tested in test_round_geom) */
#ifndef FLWM_ROUND_GEOM_H
#define FLWM_ROUND_GEOM_H

#define ROUND_MAX_RADIUS 24
/* the block above the corners and one row each below */
#define ROUND_MAX_STRIPS (ROUND_MAX_RADIUS + 1)

struct round_strip {
	int x, y, w, h;
};

/* How far row i (0 = the topmost of the r rounded rows) is cut at each side
 * for radius r: the arc through the pixel centres. */
int round_inset(int r, int i);

/* The rectangles that make a w x h window with its bottom corners rounded
 * by r: the part above the corners, then a row for each of the r rows below.
 * Returns how many (at most max); r is clamped to 0..ROUND_MAX_RADIUS. */
int round_strips(int w, int h, int r, struct round_strip *out, int max);

#endif
