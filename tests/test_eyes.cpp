// fl-eyes: where the pupil goes
#include <cmath>

#include "eyes_util.h"
#include "test.h"

using eyes::Point;
using eyes::pupil;

int main() {
  Point c{50, 50};
  // close enough: right at the pointer
  Point p = pupil(c, 40, 30, 10, {55, 52});
  CHECK_NEAR(p.x, 55.0);
  CHECK_NEAR(p.y, 52.0);
  // far right: on the reachable ellipse's edge (rx - 1.2 r = 28), level
  p = pupil(c, 40, 30, 10, {500, 50});
  CHECK_NEAR(p.x, 78.0);
  CHECK_NEAR(p.y, 50.0);
  // far up: ry - 1.2 r = 18
  p = pupil(c, 40, 30, 10, {50, -400});
  CHECK_NEAR(p.x, 50.0);
  CHECK_NEAR(p.y, 32.0);
  // a diagonal stays on the ellipse
  p = pupil(c, 40, 30, 10, {300, 300});
  double ax = 28, ay = 18, dx = p.x - 50, dy = p.y - 50;
  CHECK(std::fabs(dx * dx / (ax * ax) + dy * dy / (ay * ay) - 1.0) < 1e-9);
  CHECK(dx > 0 && dy > 0);
  // an eye too small for its pupil looks ahead
  p = pupil(c, 5, 5, 10, {300, 300});
  CHECK_NEAR(p.x, 50.0);
  CHECK_NEAR(p.y, 50.0);
  return test_result("eyes");
}
