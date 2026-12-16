// fl-wm: the rectangles that make a window with rounded bottom corners
extern "C" {
#include "round_geom.h"
}
#include "test.h"

int main() {
  // the insets follow a quarter circle: wide near the bottom, none at the top
  CHECK(round_inset(10, 0) == 0);
  CHECK(round_inset(10, 9) >= 5);
  for (int r = 1; r <= ROUND_MAX_RADIUS; r++)
    for (int i = 1; i < r; i++) CHECK(round_inset(r, i) >= round_inset(r, i - 1));
  CHECK(round_inset(0, 0) == 0);
  CHECK(round_inset(5, 5) == 0); // outside the rounded rows

  round_strip s[ROUND_MAX_STRIPS];
  int n = round_strips(200, 100, 8, s, ROUND_MAX_STRIPS);
  CHECK(n == 9);
  // the block above the corners, then one row each, to the bottom
  CHECK(s[0].x == 0 && s[0].y == 0 && s[0].w == 200 && s[0].h == 92);
  for (int i = 1; i < n; i++) {
    CHECK(s[i].h == 1 && s[i].y == 92 + i - 1);
    CHECK(s[i].x == round_inset(8, i - 1) && s[i].x + s[i].w == 200 - s[i].x);
  }
  // the rows cover every pixel row once
  int rows = 0;
  for (int i = 0; i < n; i++) rows += s[i].h;
  CHECK(rows == 100);

  // square: one rectangle; too small a window for the radius: square too
  CHECK(round_strips(200, 100, 0, s, ROUND_MAX_STRIPS) == 1 && s[0].h == 100);
  CHECK(round_strips(10, 100, 8, s, ROUND_MAX_STRIPS) == 1 && s[0].w == 10);
  // the radius is clamped, the output bounded
  CHECK(round_strips(500, 500, 100, s, ROUND_MAX_STRIPS) == ROUND_MAX_STRIPS);
  CHECK(round_strips(500, 500, 10, s, 3) == 3);
  CHECK(round_strips(0, 0, 4, s, ROUND_MAX_STRIPS) == 0);
  return test_result("round");
}
