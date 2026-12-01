// fl-eyes: where a pupil goes (unit tested)
#pragma once
#include <cmath>

namespace eyes {

struct Point {
  double x, y;
};

// The centre of a pupil of radius r in the eye whose ellipse has centre c
// and radii rx, ry, looking at p: at p when it is close enough, else on the
// edge of the ellipse the pupil's centre can reach, in p's direction.
inline Point pupil(Point c, double rx, double ry, double r, Point p) {
  double ax = rx - r * 1.2, ay = ry - r * 1.2; // the reachable ellipse
  if (ax <= 0 || ay <= 0) return c;
  double dx = p.x - c.x, dy = p.y - c.y;
  double k = (dx * dx) / (ax * ax) + (dy * dy) / (ay * ay);
  if (k <= 1.0) return p;
  double t = 1.0 / std::sqrt(k);
  return {c.x + dx * t, c.y + dy * t};
}

} // namespace eyes
