// fl-eyes: a pair of eyes that follow the pointer, in the desktop's colours.
// A toy in the spirit of xeyes. Under fl-wm the eyes follow the pointer
// anywhere on screen (fld_pointer_tracker_v1); elsewhere only over the window.
#include "fld/i18n.h"
#include <FL/Fl.H>
#include <FL/Fl_Double_Window.H>
#include <FL/fl_draw.H>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <algorithm>

#include "eyes_util.h"
#include "fld/frame_watch.h"
#include "fld/theme.h"
#include "fld/window_move.h"

namespace {

class EyesWindow : public Fl_Double_Window {
public:
  EyesWindow(int W, int H, const char *l) : Fl_Double_Window(W, H, l) {}

  void look_at(double x, double y) {
    px_ = x;
    py_ = y;
    looking_ = true;
    redraw();
  }
  void look_ahead() {
    looking_ = false;
    redraw();
  }
  void set_blink(bool b) {
    blink_ = b;
    redraw();
  }
  bool tracking = false; // fl-wm reports the pointer everywhere

  int handle(int e) override {
    switch (e) {
    case FL_ENTER:
    case FL_MOVE:
    case FL_DRAG:
      if (!tracking) look_at(Fl::event_x(), Fl::event_y());
      if (e == FL_DRAG) fld::window_drag_area(this, e);
      return 1;
    case FL_LEAVE:
      if (!tracking) look_ahead();
      return 1;
    case FL_PUSH:
    case FL_RELEASE:
      fld::window_drag_area(this, e); // the whole window is a handle to move it
      return 1;
    default:
      return Fl_Double_Window::handle(e);
    }
  }

  void draw() override {
    const fld::Palette &p = fld::palette();
    fl_color(p.bg);
    fl_rectf(0, 0, w(), h());
    int pad = 6;
    double ew = (w() - 3 * pad) / 2.0, eh = h() - 2.0 * pad;
    for (int i = 0; i < 2; i++) {
      double ex = pad + i * (ew + pad), ey = pad;
      eyes::Point c{ex + ew / 2, ey + eh / 2};
      double rx = ew / 2, ry = eh / 2;
      double r = std::min(rx, ry) * 0.32; // iris
      // the white of the eye (the theme's entry background) and its rim
      fl_color(p.bg2);
      fl_pie((int)ex, (int)ey, (int)ew, (int)eh, 0, 360);
      fl_color(p.border);
      fl_line_style(FL_SOLID, 2);
      fl_arc((int)ex, (int)ey, (int)ew, (int)eh, 0, 360);
      fl_line_style(0);
      if (blink_) {
        fl_color(p.fg_dim);
        fl_line_style(FL_SOLID, 3);
        fl_line((int)ex + 4, (int)c.y, (int)(ex + ew) - 4, (int)c.y);
        fl_line_style(0);
        continue;
      }
      eyes::Point at = looking_ ? eyes::pupil(c, rx, ry, r, {px_, py_}) : c;
      fl_color(p.accent); // the iris in the accent colour
      fl_pie((int)(at.x - r), (int)(at.y - r), (int)(2 * r), (int)(2 * r), 0, 360);
      fl_color(p.fg); // the pupil
      double q = r * 0.55;
      fl_pie((int)(at.x - q), (int)(at.y - q), (int)(2 * q), (int)(2 * q), 0, 360);
      fl_color(p.bg2); // a glint
      double g = r * 0.22;
      fl_pie((int)(at.x - r * 0.35 - g), (int)(at.y - r * 0.35 - g), (int)(2 * g), (int)(2 * g), 0, 360);
    }
  }

private:
  double px_ = 0, py_ = 0;
  bool looking_ = false, blink_ = false;
};

EyesWindow *g_win = nullptr;
fld::FrameWatch *g_watch = nullptr;

void pointer_cb(double x, double y, void *) { g_win->look_at(x, y); }

void blink_cb(void *) {
  // a blink every few seconds, while anyone can see it
  if (g_win->shown() && (!g_watch || g_watch->visible())) {
    g_win->set_blink(true);
    Fl::add_timeout(0.15, [](void *) { g_win->set_blink(false); });
  }
  Fl::repeat_timeout(3.0 + (rand() % 5000) / 1000.0, blink_cb);
}

} // namespace

int main(int argc, char **argv) {
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
      printf("usage: fl-eyes\nA pair of eyes that follow the pointer.\n");
      return 0;
    }
  }
  fld::init_app("fl-eyes", argc, argv);
  srand((unsigned)time(nullptr));
  g_win = new EyesWindow(180, 110, _("Eyes"));
  g_win->size_range(60, 40);
  g_win->resizable(g_win);
  g_win->end();
  fld::set_window_icon(g_win, "view-reveal");
  g_win->show(); // not show(argc, argv): it resets the theme colors
  g_win->tracking = fld::track_pointer(g_win, pointer_cb, nullptr);
  g_watch = new fld::FrameWatch(g_win);
  Fl::add_timeout(4.0, blink_cb);
  return Fl::run();
}
