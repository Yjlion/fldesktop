// fldesktop's FLTK front end for NetSurf: the FLTK side. Draws what the core
// plots, measures text for its layout, keeps its bitmaps and turns FLTK's
// events into the core's. See nsfl_c.h for the boundary with gui.c.
//
// SPDX-License-Identifier: GPL-2.0-only
#include "nsfl.h"

#include <FL/Fl.H>
#include <FL/Fl_Image.H>
#include <FL/Fl_Menu_Item.H>
#include <FL/Fl_Scrollbar.H>
#include <FL/Fl_Window.H>
#include <FL/fl_draw.H>
#include <FL/platform.H>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <set>
#include <vector>

#include "nsfl_c.h"

extern char **environ;

namespace nsfl {

namespace {
Host *g_host = nullptr;
bool g_quit = false;
std::string g_paste; // the text of the last paste, for the core's clipboard get

// the area the current view draws into: the core's clip stays inside it
int g_area_x = 0, g_area_y = 0, g_area_w = 0, g_area_h = 0;
bool g_clip_pushed = false;
} // namespace

void draw_area_begin(int x, int y, int w, int h) { g_area_x = x, g_area_y = y, g_area_w = w, g_area_h = h; }

void draw_area_end() {
  if (g_clip_pushed) {
    fl_pop_clip();
    g_clip_pushed = false;
  }
  fl_line_style(0);
}

// ---------------------------------------------------------------------------
// The page area: the core draws into it and gets its events

class Canvas : public Fl_Widget {
public:
  View *view;
  Canvas(int x, int y, int w, int h, View *v) : Fl_Widget(x, y, w, h), view(v) {}
  void draw() override;
  int handle(int e) override;
  int doc_x() const { return Fl::event_x() - x() + view->scroll_x(); }
  int doc_y() const { return Fl::event_y() - y() + view->scroll_y(); }
  int mods() const {
    int m = 0;
    if (Fl::event_state(FL_SHIFT)) m |= NSFL_MOUSE_MOD_1;
    if (Fl::event_state(FL_CTRL)) m |= NSFL_MOUSE_MOD_2;
    if (Fl::event_state(FL_ALT)) m |= NSFL_MOUSE_MOD_3;
    return m;
  }
  bool key(int k);
};

void Canvas::draw() {
  int cx, cy, cw, ch;
  fl_clip_box(x(), y(), w(), h(), cx, cy, cw, ch);
  fl_push_clip(cx, cy, cw, ch);
  fl_color(FL_WHITE);
  fl_rectf(cx, cy, cw, ch);
  if (view->bw) {
    draw_area_begin(cx, cy, cw, ch);
    nsfl_bw_redraw(view->bw, x() - view->scroll_x(), y() - view->scroll_y(), cx, cy, cx + cw, cy + ch);
    draw_area_end();
    if (view->caret_h > 0) {
      int px = x() + view->caret_x - view->scroll_x(), py = y() + view->caret_y - view->scroll_y();
      fl_color(FL_BLACK);
      fl_yxline(px, py, py + view->caret_h - 1);
    }
  }
  fl_pop_clip();
}

// a key for the core: NetSurf's control codes, else the typed characters
bool Canvas::key(int k) {
  bool ctrl = Fl::event_state(FL_CTRL), shift = Fl::event_state(FL_SHIFT);
  uint32_t code = 0;
  switch (k) {
  case FL_BackSpace: code = ctrl ? NSFL_KEY_DELETE_WORD_LEFT : NSFL_KEY_DELETE_LEFT; break;
  case FL_Delete: code = ctrl ? NSFL_KEY_DELETE_WORD_RIGHT : NSFL_KEY_DELETE_RIGHT; break;
  case FL_Tab: code = shift ? NSFL_KEY_SHIFT_TAB : NSFL_KEY_TAB; break;
  case FL_Enter:
  case FL_KP_Enter: code = NSFL_KEY_CR; break;
  case FL_Escape: code = NSFL_KEY_ESCAPE; break;
  case FL_Left: code = ctrl ? NSFL_KEY_WORD_LEFT : NSFL_KEY_LEFT; break;
  case FL_Right: code = ctrl ? NSFL_KEY_WORD_RIGHT : NSFL_KEY_RIGHT; break;
  case FL_Up: code = NSFL_KEY_UP; break;
  case FL_Down: code = NSFL_KEY_DOWN; break;
  case FL_Home: code = ctrl ? NSFL_KEY_TEXT_START : NSFL_KEY_LINE_START; break;
  case FL_End: code = ctrl ? NSFL_KEY_TEXT_END : NSFL_KEY_LINE_END; break;
  case FL_Page_Up: code = NSFL_KEY_PAGE_UP; break;
  case FL_Page_Down: code = NSFL_KEY_PAGE_DOWN; break;
  default: break;
  }
  if (ctrl && !Fl::event_state(FL_ALT)) {
    switch (k) {
    case 'a': code = NSFL_KEY_SELECT_ALL; break;
    case 'c': code = NSFL_KEY_COPY_SELECTION; break;
    case 'x': code = NSFL_KEY_CUT_SELECTION; break;
    case 'z': code = shift ? NSFL_KEY_REDO : NSFL_KEY_UNDO; break;
    case 'y': code = NSFL_KEY_REDO; break;
    case 'v': Fl::paste(*this, 1); return true; // FL_PASTE follows
    default: break;
    }
    if (!code) return false; // the program's shortcuts
  }
  if (code) return nsfl_bw_key(view->bw, code);
  // typed text, one character at a time
  const char *t = Fl::event_text();
  int len = Fl::event_length();
  if (len <= 0 || (unsigned char)t[0] < 32) return false;
  bool used = false;
  for (const char *p = t, *e = t + len; p < e;) {
    int n;
    unsigned c = fl_utf8decode(p, e, &n);
    if (n < 1) break;
    used |= nsfl_bw_key(view->bw, c);
    p += n;
  }
  return used;
}

int Canvas::handle(int e) {
  if (!view->bw) return Fl_Widget::handle(e);
  switch (e) {
  case FL_ENTER: return 1;
  case FL_LEAVE: window()->cursor(FL_CURSOR_DEFAULT); return 1;
  case FL_FOCUS: return 1;
  case FL_UNFOCUS: nsfl_bw_remove_caret(view->bw); return 1;
  case FL_MOVE: nsfl_bw_mouse_track(view->bw, mods(), doc_x(), doc_y()); return 1;
  case FL_PUSH: {
    if (Fl::focus() != this) take_focus();
    int b = Fl::event_button();
    if (b == 3) {
      char *link = nullptr, *image = nullptr;
      nsfl_bw_remove_caret(view->bw);
      nsfl_bw_features(view->bw, doc_x(), doc_y(), &link, &image);
      std::string l = link ? link : "", i = image ? image : "";
      free(link);
      free(image);
      if (g_host) g_host->context_menu(view, l, i);
      return 1;
    }
    if (b == 8 || b == 9) { // the mouse's back and forward buttons
      if (b == 8) view->back();
      else view->forward();
      return 1;
    }
    if (b != 1 && b != 2) return 0;
    view->press_x = doc_x(), view->press_y = doc_y();
    view->mouse_state = b == 1 ? NSFL_MOUSE_PRESS_1 : NSFL_MOUSE_PRESS_2;
    if (Fl::event_clicks() == 1) view->mouse_state |= NSFL_MOUSE_DOUBLE_CLICK;
    else if (Fl::event_clicks() >= 2) view->mouse_state |= NSFL_MOUSE_TRIPLE_CLICK;
    view->mouse_state |= mods();
    view->dragged = false;
    nsfl_bw_mouse_click(view->bw, view->mouse_state, view->press_x, view->press_y);
    return 1;
  }
  case FL_DRAG: {
    int x = doc_x(), y = doc_y();
    if (!view->dragged && std::abs(x - view->press_x) < 5 && std::abs(y - view->press_y) < 5) return 1;
    view->dragged = true;
    if (view->mouse_state & NSFL_MOUSE_PRESS_1) {
      nsfl_bw_mouse_click(view->bw, NSFL_MOUSE_DRAG_1, view->press_x, view->press_y);
      view->mouse_state ^= NSFL_MOUSE_PRESS_1 | NSFL_MOUSE_HOLDING_1;
      view->mouse_state |= NSFL_MOUSE_DRAG_ON;
    } else if (view->mouse_state & NSFL_MOUSE_PRESS_2) {
      nsfl_bw_mouse_click(view->bw, NSFL_MOUSE_DRAG_2, view->press_x, view->press_y);
      view->mouse_state ^= NSFL_MOUSE_PRESS_2 | NSFL_MOUSE_HOLDING_2;
      view->mouse_state |= NSFL_MOUSE_DRAG_ON;
    }
    view->mouse_state = (view->mouse_state & ~(NSFL_MOUSE_MOD_1 | NSFL_MOUSE_MOD_2 | NSFL_MOUSE_MOD_3)) | mods();
    nsfl_bw_mouse_track(view->bw, view->mouse_state, x, y);
    return 1;
  }
  case FL_RELEASE: {
    int &s = view->mouse_state;
    if (s & NSFL_MOUSE_PRESS_1) s ^= NSFL_MOUSE_PRESS_1 | NSFL_MOUSE_CLICK_1;
    else if (s & NSFL_MOUSE_PRESS_2) s ^= NSFL_MOUSE_PRESS_2 | NSFL_MOUSE_CLICK_2;
    s = (s & ~(NSFL_MOUSE_MOD_1 | NSFL_MOUSE_MOD_2 | NSFL_MOUSE_MOD_3)) | mods();
    if (s & (NSFL_MOUSE_CLICK_1 | NSFL_MOUSE_CLICK_2)) nsfl_bw_mouse_click(view->bw, s, doc_x(), doc_y());
    else nsfl_bw_mouse_track(view->bw, 0, doc_x(), doc_y());
    s = 0;
    return 1;
  }
  case FL_MOUSEWHEEL: {
    int dx = Fl::event_dx() * 48, dy = Fl::event_dy() * 48;
    if (Fl::event_state(FL_CTRL)) { // zoom
      view->zoom(std::max(0.3, std::min(3.0, view->zoom() * (dy < 0 ? 1.1 : 1 / 1.1))));
      return 1;
    }
    if (!nsfl_bw_scroll_at(view->bw, doc_x(), doc_y(), dx, dy))
      view->scroll_to(view->scroll_x() + dx, view->scroll_y() + dy);
    return 1;
  }
  case FL_KEYBOARD: {
    int k = Fl::event_key();
    if (key(k)) return 1;
    if (Fl::event_state(FL_CTRL | FL_ALT | FL_META)) return 0;
    // keys the page did not take scroll it
    int page = std::max(40, h() - 40);
    switch (k) {
    case FL_Up: view->scroll_to(view->scroll_x(), view->scroll_y() - 48); return 1;
    case FL_Down: view->scroll_to(view->scroll_x(), view->scroll_y() + 48); return 1;
    case FL_Left: view->scroll_to(view->scroll_x() - 48, view->scroll_y()); return 1;
    case FL_Right: view->scroll_to(view->scroll_x() + 48, view->scroll_y()); return 1;
    case FL_Page_Up: view->scroll_to(view->scroll_x(), view->scroll_y() - page); return 1;
    case FL_Page_Down: view->scroll_to(view->scroll_x(), view->scroll_y() + page); return 1;
    case ' ':
      view->scroll_to(view->scroll_x(), view->scroll_y() + (Fl::event_state(FL_SHIFT) ? -page : page));
      return 1;
    case FL_Home: view->scroll_to(0, 0); return 1;
    case FL_End: view->scroll_to(view->scroll_x(), INT_MAX / 2); return 1;
    case FL_BackSpace: view->back(); return 1;
    default: return 0;
    }
  }
  case FL_PASTE:
    g_paste.assign(Fl::event_text(), Fl::event_length());
    nsfl_bw_key(view->bw, NSFL_KEY_PASTE);
    return 1;
  default: return Fl_Widget::handle(e);
  }
}

// ---------------------------------------------------------------------------
// View

View::View(int x, int y, int w, int h) : Fl_Group(x, y, w, h) {
  box(FL_FLAT_BOX);
  color(FL_WHITE);
  int sb = Fl::scrollbar_size();
  canvas = new Canvas(x, y, w - sb, h - sb, this);
  vbar = new Fl_Scrollbar(x + w - sb, y, sb, h - sb);
  vbar->type(FL_VERTICAL);
  vbar->callback([](Fl_Widget *, void *d) { ((View *)d)->canvas->redraw(); }, this);
  hbar = new Fl_Scrollbar(x, y + h - sb, w - sb, sb);
  hbar->type(FL_HORIZONTAL);
  hbar->callback([](Fl_Widget *, void *d) { ((View *)d)->canvas->redraw(); }, this);
  vbar->hide();
  hbar->hide();
  end();
  resizable(canvas);
  layout_children();
}

View::~View() {
  if (bw) {
    struct browser_window *b = bw;
    bw = nullptr;
    nsfl_bw_destroy(b);
  }
}

int View::scroll_x() const { return hbar->visible() ? (int)hbar->value() : 0; }
int View::scroll_y() const { return vbar->visible() ? (int)vbar->value() : 0; }

void View::layout_children() {
  int sb = Fl::scrollbar_size();
  // a bar only where the page is larger than the view. The page is laid out
  // for the width less a vertical bar (nsfl_view_get_dimensions) and comes
  // out a few pixels larger than asked (CSS pixel rounding: 559 for 554):
  // that is no reason to scroll.
  const int slack = 8;
  bool hz = extent_w > w() - sb + slack;
  bool v = extent_h > h() - (hz ? sb : 0) + slack;
  int cw = w() - (v ? sb : 0), ch = h() - (hz ? sb : 0);
  canvas->resize(x(), y(), cw, ch);
  vbar->resize(x() + cw, y(), sb, ch);
  hbar->resize(x(), y() + ch, cw, sb);
  int sx = hbar->value(), sy = vbar->value();
  if (v) {
    vbar->show();
    vbar->value(std::max(0, std::min(sy, extent_h - ch)), ch, 0, std::max(extent_h, ch));
    vbar->linesize(48);
  } else {
    vbar->value(0, 1, 0, 1);
    vbar->hide();
  }
  if (hz) {
    hbar->show();
    hbar->value(std::max(0, std::min(sx, extent_w - cw)), cw, 0, std::max(extent_w, cw));
    hbar->linesize(48);
  } else {
    hbar->value(0, 1, 0, 1);
    hbar->hide();
  }
  redraw();
}

void View::resize(int X, int Y, int W, int H) {
  bool changed = W != w() || H != h();
  Fl_Widget::resize(X, Y, W, H);
  layout_children();
  if (changed && bw) nsfl_bw_reformat(bw);
}

void View::update_extent() {
  int w = 0, h = 0;
  if (bw && nsfl_bw_extent(bw, &w, &h) == 0) {
    extent_w = w, extent_h = h;
    layout_children();
  }
}

void View::scroll_to(int sx, int sy) {
  int mx = std::max(0, extent_w - canvas->w()), my = std::max(0, extent_h - canvas->h());
  sx = std::max(0, std::min(sx, mx)), sy = std::max(0, std::min(sy, my));
  if (hbar->visible()) hbar->value(sx);
  if (vbar->visible()) vbar->value(sy);
  canvas->redraw();
}

int View::handle(int e) {
  // the wheel over the scroll bars scrolls the page too
  if (e == FL_MOUSEWHEEL && !Fl::event_inside(canvas)) {
    scroll_to(scroll_x() + Fl::event_dx() * 48, scroll_y() + Fl::event_dy() * 48);
    return 1;
  }
  return Fl_Group::handle(e);
}

void View::navigate(const std::string &url) {
  if (bw) nsfl_bw_navigate(bw, url.c_str());
}
void View::back() {
  if (bw && nsfl_bw_can_back(bw)) nsfl_bw_back(bw);
}
void View::forward() {
  if (bw && nsfl_bw_can_forward(bw)) nsfl_bw_forward(bw);
}
bool View::can_back() const { return bw && nsfl_bw_can_back(bw); }
bool View::can_forward() const { return bw && nsfl_bw_can_forward(bw); }
void View::reload() {
  if (bw) nsfl_bw_reload(bw);
}
void View::stop() {
  if (bw) nsfl_bw_stop(bw);
}
void View::close() {
  if (bw) {
    struct browser_window *b = bw;
    nsfl_bw_destroy(b); // view_closed() follows (nsfl_view_destroy)
  } else if (g_host) {
    g_host->view_closed(this);
  }
}
void View::zoom(double z) {
  if (bw) nsfl_bw_set_scale(bw, (float)z);
}
double View::zoom() const { return bw ? nsfl_bw_get_scale(bw) : 1.0; }
void View::find(const std::string &text, bool forwards, bool match_case) {
  if (bw) nsfl_bw_search(bw, this, text.c_str(), forwards, match_case);
}
void View::find_clear() {
  if (bw) nsfl_bw_search_clear(bw);
}
void View::copy() {
  if (bw) nsfl_bw_key(bw, NSFL_KEY_COPY_SELECTION);
}
void View::select_all() {
  if (bw) nsfl_bw_key(bw, NSFL_KEY_SELECT_ALL);
}
void View::canvas_focus() { canvas->take_focus(); }

void View::download(const std::string &url) {
  if (bw) nsfl_bw_download(bw, url.c_str());
}

// ---------------------------------------------------------------------------
// The core and the loop

namespace {
struct Fd {
  int fd, when;
  bool operator<(const Fd &o) const { return fd < o.fd || (fd == o.fd && when < o.when); }
  bool operator==(const Fd &o) const { return fd == o.fd && when == o.when; }
};
std::set<Fd> g_fds, g_new_fds;
void fd_ready(int, void *) {} // Fl::wait() returns; the loop polls the core
void collect_fd(int fd, int rd, int wr) { g_new_fds.insert({fd, (rd ? FL_READ : 0) | (wr ? FL_WRITE : 0)}); }
} // namespace

bool init(int &argc, char **argv, Host *host, const std::string &resources, const std::string &config_dir,
          const std::string &cache_dir) {
  g_host = host;
  fl_open_display(); // text is measured before the first window shows
  return nsfl_core_init(resources.c_str(), config_dir.c_str(), cache_dir.c_str(), &argc, argv) == 0;
}

void run() {
  g_quit = false;
  while (!g_quit && Fl::first_window()) {
    g_new_fds.clear();
    int ms = nsfl_core_poll(collect_fd);
    if (g_new_fds != g_fds) {
      for (auto &f : g_fds) Fl::remove_fd(f.fd);
      for (auto &f : g_new_fds) Fl::add_fd(f.fd, f.when, fd_ready);
      g_fds = g_new_fds;
    }
    Fl::wait(ms < 0 ? 0.5 : std::min(0.5, ms / 1000.0));
  }
  for (auto &f : g_fds) Fl::remove_fd(f.fd);
  g_fds.clear();
}

void quit() { g_quit = true; }

void finish() { nsfl_core_finish(); }

bool open(const std::string &url, View *opener, bool tab) {
  return nsfl_bw_open(url.empty() ? nullptr : url.c_str(), opener ? opener->bw : nullptr, tab) == 0;
}

std::string omni_url(const std::string &text) {
  char *u = nsfl_omni(text.c_str());
  std::string s = u ? u : "";
  free(u);
  return s;
}

} // namespace nsfl

using nsfl::View;

// ---------------------------------------------------------------------------
// For the core (nsfl_c.h)

extern "C" {

struct browser_window *nsfl_view_bw(void *v) { return ((View *)v)->bw; }

void *nsfl_view_create(struct browser_window *bw, void *existing, int tab, int foreground) {
  if (!nsfl::g_host) return nullptr;
  View *v = nsfl::g_host->create_view((View *)existing, tab != 0, foreground != 0);
  if (v) v->bw = bw;
  return v;
}

void nsfl_view_destroy(void *view) {
  View *v = (View *)view;
  nsfl::close_core_windows(v); // page info and local history hold its browser window
  v->bw = nullptr;
  if (nsfl::g_host) nsfl::g_host->view_closed(v);
}

void nsfl_view_invalidate(void *view, int all, int x0, int y0, int x1, int y1) {
  View *v = (View *)view;
  if (all) {
    v->canvas->redraw();
    return;
  }
  int sx = v->scroll_x(), sy = v->scroll_y();
  v->canvas->damage(FL_DAMAGE_ALL, v->canvas->x() + x0 - sx, v->canvas->y() + y0 - sy, x1 - x0, y1 - y0);
}

bool nsfl_view_get_scroll(void *view, int *sx, int *sy) {
  View *v = (View *)view;
  *sx = v->scroll_x();
  *sy = v->scroll_y();
  return true;
}

void nsfl_view_set_scroll(void *view, int x, int y) { ((View *)view)->scroll_to(x, y); }

void nsfl_view_get_dimensions(void *view, int *w, int *h) {
  View *v = (View *)view;
  // the width less a vertical bar, whether one is shown or not: the page
  // keeps its layout when it grows long enough to scroll
  *w = std::max(1, v->w() - Fl::scrollbar_size());
  *h = v->h();
}

void nsfl_view_update_extent(void *view) { ((View *)view)->update_extent(); }

void nsfl_view_throbber(void *view, int on) {
  View *v = (View *)view;
  v->loading_ = on != 0;
  if (nsfl::g_host) nsfl::g_host->loading_changed(v, v->loading_);
}

void nsfl_view_new_content(void *view) {
  View *v = (View *)view;
  v->caret_h = 0;
  v->canvas->redraw();
}

void nsfl_view_set_title(void *view, const char *title) {
  View *v = (View *)view;
  v->title_ = title ? title : "";
  if (nsfl::g_host) nsfl::g_host->title_changed(v, v->title_);
}

void nsfl_view_set_url(void *view, const char *url) {
  View *v = (View *)view;
  v->url_ = url ? url : "";
  if (nsfl::g_host) nsfl::g_host->url_changed(v, v->url_);
}

void nsfl_view_set_status(void *view, const char *text) {
  View *v = (View *)view;
  v->status_ = text ? text : "";
  if (nsfl::g_host) nsfl::g_host->status_changed(v, v->status_);
}

void nsfl_view_set_pointer(void *view, int shape) {
  View *v = (View *)view;
  Fl_Cursor c = FL_CURSOR_DEFAULT;
  switch (shape) {
  case NSFL_POINTER_POINT: c = FL_CURSOR_HAND; break;
  case NSFL_POINTER_CARET: c = FL_CURSOR_INSERT; break;
  case NSFL_POINTER_UP:
  case NSFL_POINTER_DOWN: c = FL_CURSOR_NS; break;
  case NSFL_POINTER_LEFT:
  case NSFL_POINTER_RIGHT: c = FL_CURSOR_WE; break;
  case NSFL_POINTER_RU:
  case NSFL_POINTER_LD: c = FL_CURSOR_NESW; break;
  case NSFL_POINTER_LU:
  case NSFL_POINTER_RD: c = FL_CURSOR_NWSE; break;
  case NSFL_POINTER_CROSS: c = FL_CURSOR_CROSS; break;
  case NSFL_POINTER_MOVE: c = FL_CURSOR_MOVE; break;
  case NSFL_POINTER_WAIT:
  case NSFL_POINTER_PROGRESS: c = FL_CURSOR_WAIT; break;
  case NSFL_POINTER_HELP: c = FL_CURSOR_HELP; break;
  case NSFL_POINTER_NO_DROP:
  case NSFL_POINTER_NOT_ALLOWED: c = FL_CURSOR_DEFAULT; break;
  default: break;
  }
  if (v->window() && Fl::belowmouse() == v->canvas) v->window()->cursor(c);
}

void nsfl_view_place_caret(void *view, int x, int y, int h) {
  View *v = (View *)view;
  v->caret_x = x, v->caret_y = y, v->caret_h = h;
  v->canvas->redraw();
}

void nsfl_view_remove_caret(void *view) {
  View *v = (View *)view;
  if (v->caret_h) {
    v->caret_h = 0;
    v->canvas->redraw();
  }
}

int nsfl_view_select_menu(void *view, const char *const *items, const bool *selected, int n) {
  (void)view;
  if (n <= 0) return -1;
  std::vector<std::string> labels((size_t)n);
  std::vector<Fl_Menu_Item> menu((size_t)n + 1);
  for (int i = 0; i < n; i++) {
    // '@' and '&' are label markup to FLTK
    for (const char *p = items[i]; *p; p++) {
      if (*p == '@' || *p == '&') labels[(size_t)i] += *p;
      labels[(size_t)i] += *p;
    }
    Fl_Menu_Item &m = menu[(size_t)i];
    memset(&m, 0, sizeof m);
    m.text = labels[(size_t)i].c_str();
    m.flags = FL_MENU_RADIO | (selected[i] ? FL_MENU_VALUE : 0);
  }
  memset(&menu[(size_t)n], 0, sizeof(Fl_Menu_Item));
  const Fl_Menu_Item *picked = menu[0].popup(Fl::event_x(), Fl::event_y());
  return picked ? (int)(picked - &menu[0]) : -1;
}

char *nsfl_choose_file(void) {
  std::string f = nsfl::g_host ? nsfl::g_host->choose_file() : "";
  return f.empty() ? nullptr : strdup(f.c_str());
}

void nsfl_search_status(void *ctx, bool found) {
  if (nsfl::g_host && ctx) nsfl::g_host->find_result((View *)ctx, found);
}

char *nsfl_download_path(const char *name, const char *mime, unsigned long long size) {
  if (!nsfl::g_host) return nullptr;
  std::string p = nsfl::g_host->download_path(name ? name : "download", mime ? mime : "", size);
  return p.empty() ? nullptr : strdup(p.c_str());
}

void nsfl_download_done(const char *path, int ok, const char *error) {
  if (nsfl::g_host) nsfl::g_host->download_done(path ? path : "", ok != 0, error ? error : "");
}

void nsfl_clipboard_set(const char *text, size_t len) {
  if (len) Fl::copy(text, (int)len, 1);
}

void nsfl_clipboard_get(char **text, size_t *len) {
  *len = nsfl::g_paste.size();
  *text = (char *)malloc(*len + 1);
  if (*text) memcpy(*text, nsfl::g_paste.c_str(), *len + 1);
  else *len = 0;
}

void nsfl_launch_url(const char *url) {
  const char *argv[] = {"xdg-open", url, nullptr};
  pid_t pid;
  if (posix_spawnp(&pid, "xdg-open", nullptr, nullptr, (char *const *)argv, environ) == 0) {
    // reaped later: no zombie waits on us
    Fl::add_timeout(5.0, [](void *p) { waitpid((pid_t)(intptr_t)p, nullptr, WNOHANG); }, (void *)(intptr_t)pid);
  }
}

// ---------------------------------------------------------------------------
// Drawing

static void set_rgb(uint32_t c) { fl_color((uchar)(c >> 16), (uchar)(c >> 8), (uchar)c); }

static void set_stroke(int type, int w) {
  int style = type == NSFL_STROKE_DOT ? FL_DOT : type == NSFL_STROKE_DASH ? FL_DASH : FL_SOLID;
  fl_line_style(style | FL_CAP_FLAT, w);
}

void nsfl_plot_clip(int x0, int y0, int x1, int y1) {
  using namespace nsfl;
  if (g_clip_pushed) fl_pop_clip();
  int ax = std::max(x0, g_area_x), ay = std::max(y0, g_area_y);
  int bx = std::min(x1, g_area_x + g_area_w), by = std::min(y1, g_area_y + g_area_h);
  fl_push_clip(ax, ay, std::max(0, bx - ax), std::max(0, by - ay));
  g_clip_pushed = true;
}

void nsfl_plot_rect(int x0, int y0, int x1, int y1, int fill, uint32_t fill_rgb, int stroke_type, int stroke_w,
                    uint32_t stroke_rgb) {
  if (fill) {
    set_rgb(fill_rgb);
    fl_rectf(x0, y0, x1 - x0, y1 - y0);
  }
  if (stroke_type != NSFL_STROKE_NONE) {
    set_rgb(stroke_rgb);
    set_stroke(stroke_type, stroke_w);
    fl_loop(x0, y0, x1, y0, x1, y1, x0, y1);
    fl_line_style(0);
  }
}

void nsfl_plot_line(int x0, int y0, int x1, int y1, int stroke_type, int stroke_w, uint32_t rgb) {
  if (stroke_type == NSFL_STROKE_NONE) return;
  set_rgb(rgb);
  set_stroke(stroke_type, stroke_w);
  fl_line(x0, y0, x1, y1);
  fl_line_style(0);
}

void nsfl_plot_polygon(const int *p, unsigned n, uint32_t fill_rgb) {
  if (n < 3) return;
  set_rgb(fill_rgb);
  fl_begin_complex_polygon();
  for (unsigned i = 0; i < n; i++) fl_vertex(p[2 * i], p[2 * i + 1]);
  fl_end_complex_polygon();
}

// NetSurf's path: commands (move, close, line, bezier) followed by their points
static void path_vertices(const float *p, unsigned n, bool fill) {
  float cx = 0, cy = 0, sx = 0, sy = 0;
  bool open = false;
  for (unsigned i = 0; i < n;) {
    int cmd = (int)p[i];
    if (cmd == 0) { // move
      if (i + 2 >= n) break;
      if (open) {
        if (fill) fl_gap();
        else {
          fl_end_line();
          fl_begin_line();
        }
      }
      cx = sx = p[i + 1], cy = sy = p[i + 2];
      fl_vertex(cx, cy);
      open = true;
      i += 3;
    } else if (cmd == 1) { // close
      fl_vertex(sx, sy);
      cx = sx, cy = sy;
      i += 1;
    } else if (cmd == 2) { // line
      if (i + 2 >= n) break;
      cx = p[i + 1], cy = p[i + 2];
      fl_vertex(cx, cy);
      i += 3;
    } else if (cmd == 3) { // bezier
      if (i + 6 >= n) break;
      fl_curve(cx, cy, p[i + 1], p[i + 2], p[i + 3], p[i + 4], p[i + 5], p[i + 6]);
      cx = p[i + 5], cy = p[i + 6];
      i += 7;
    } else {
      break;
    }
  }
}

void nsfl_plot_path(const float *p, unsigned n, const float t[6], int fill, uint32_t fill_rgb, int stroke_type,
                    int stroke_w, uint32_t stroke_rgb) {
  if (n == 0) return;
  fl_push_matrix();
  fl_mult_matrix(t[0], t[1], t[2], t[3], t[4], t[5]);
  if (fill) {
    set_rgb(fill_rgb);
    fl_begin_complex_polygon();
    path_vertices(p, n, true);
    fl_end_complex_polygon();
  }
  if (stroke_type != NSFL_STROKE_NONE) {
    set_rgb(stroke_rgb);
    set_stroke(stroke_type, stroke_w);
    fl_begin_line();
    path_vertices(p, n, false);
    fl_end_line();
    fl_line_style(0);
  }
  fl_pop_matrix();
}

void nsfl_plot_arc(int x, int y, int r, int a1, int a2, int stroke_w, uint32_t rgb) {
  set_rgb(rgb);
  fl_line_style(FL_SOLID, stroke_w);
  fl_arc(x - r, y - r, 2 * r, 2 * r, a1, a2);
  fl_line_style(0);
}

void nsfl_plot_disc(int x, int y, int r, int fill, uint32_t fill_rgb, int stroke_type, uint32_t stroke_rgb) {
  if (fill) {
    set_rgb(fill_rgb);
    fl_pie(x - r, y - r, 2 * r, 2 * r, 0, 360);
  }
  if (stroke_type != NSFL_STROKE_NONE) {
    set_rgb(stroke_rgb);
    fl_arc(x - r, y - r, 2 * r, 2 * r, 0, 360);
  }
}

// ---------------------------------------------------------------------------
// Bitmaps

struct NsBitmap {
  int w, h;
  bool opaque = false;
  std::vector<unsigned char> buf;
  Fl_RGB_Image *img = nullptr; // made when drawn, dropped when changed
  ~NsBitmap() { delete img; }
};

void *nsfl_bitmap_create(int w, int h, int clear) {
  (void)clear; // vectors start cleared
  if (w <= 0 || h <= 0 || (long)w * h > 64L * 1024 * 1024) return nullptr;
  NsBitmap *b = new NsBitmap;
  b->w = w, b->h = h;
  b->buf.assign((size_t)w * h * 4, 0);
  return b;
}
void nsfl_bitmap_destroy(void *b) { delete (NsBitmap *)b; }
unsigned char *nsfl_bitmap_buffer(void *b) { return ((NsBitmap *)b)->buf.data(); }
size_t nsfl_bitmap_rowstride(void *b) { return (size_t)((NsBitmap *)b)->w * 4; }
int nsfl_bitmap_width(void *b) { return ((NsBitmap *)b)->w; }
int nsfl_bitmap_height(void *b) { return ((NsBitmap *)b)->h; }
void nsfl_bitmap_set_opaque(void *b, bool opaque) { ((NsBitmap *)b)->opaque = opaque; }
bool nsfl_bitmap_get_opaque(void *b) { return ((NsBitmap *)b)->opaque; }
void nsfl_bitmap_modified(void *v) {
  NsBitmap *b = (NsBitmap *)v;
  delete b->img;
  b->img = nullptr;
}

void nsfl_plot_bitmap(void *v, int x, int y, int w, int h, int repeat_x, int repeat_y) {
  NsBitmap *b = (NsBitmap *)v;
  if (!b || w <= 0 || h <= 0) return;
  if (!b->img) b->img = new Fl_RGB_Image(b->buf.data(), b->w, b->h, 4);
  b->img->scale(w, h, 0, 1);
  if (!repeat_x && !repeat_y) {
    b->img->draw(x, y);
    return;
  }
  // a tiled background: from x, y over what is shown
  int cx, cy, cw, ch;
  fl_clip_box(nsfl::g_area_x, nsfl::g_area_y, nsfl::g_area_w, nsfl::g_area_h, cx, cy, cw, ch);
  int x0 = x, y0 = y, x1 = x + w, y1 = y + h;
  if (repeat_x) {
    x0 = x - ((x - cx) / w + ((x - cx) % w > 0 ? 1 : 0)) * w;
    x1 = cx + cw;
  }
  if (repeat_y) {
    y0 = y - ((y - cy) / h + ((y - cy) % h > 0 ? 1 : 0)) * h;
    y1 = cy + ch;
  }
  if ((long)(x1 - x0) / w * ((y1 - y0) / h) > 20000) return; // a 1-pixel tile over a large page
  for (int ty = y0; ty < y1; ty += h)
    for (int tx = x0; tx < x1; tx += w) b->img->draw(tx, ty);
}

// ---------------------------------------------------------------------------
// Text

static Fl_Font font_for(int family, int weight, int italic) {
  Fl_Font f = family == 1 ? FL_TIMES : family == 2 ? FL_COURIER : FL_HELVETICA;
  if (weight >= 600) f += FL_BOLD;
  if (italic) f += FL_ITALIC;
  return f;
}

// NetSurf's size: points, fixed point with 10 bits
static Fl_Fontsize px_for(int size) { return (Fl_Fontsize)std::max(1L, std::lround(size / 1024.0 * 96.0 / 72.0)); }

static void set_font(int family, int weight, int italic, int size) {
  fl_font(font_for(family, weight, italic), px_for(size));
}

void nsfl_plot_text(int family, int weight, int italic, int size, uint32_t rgb, int x, int y, const char *text,
                    size_t len) {
  set_font(family, weight, italic, size);
  set_rgb(rgb);
  fl_draw(text, (int)len, x, y);
}

int nsfl_text_width(int family, int weight, int italic, int size, const char *text, size_t len) {
  set_font(family, weight, italic, size);
  return (int)std::lround(fl_width(text, (int)len));
}

size_t nsfl_text_offset(int family, int weight, int italic, int size, const char *text, size_t len, int x,
                        int split, int *actual_x) {
  set_font(family, weight, italic, size);
  const char *e = text + len;
  double w = 0;            // the width of the text before p
  size_t space = SIZE_MAX; // split: the last space whose text before it fits
  double space_w = 0;
  for (const char *p = text; p < e;) {
    int n = fl_utf8len1(*p);
    if (n < 1 || p + n > e) n = 1;
    size_t off = (size_t)(p - text);
    if (split) {
      if (*p == ' ') {
        if (w <= x) space = off, space_w = w;
        else if (space == SIZE_MAX) { // no space fits: the first one after x
          *actual_x = (int)std::lround(w);
          return off;
        }
      }
      if (w > x && space != SIZE_MAX) break;
      w += fl_width(p, n);
    } else {
      double cw = fl_width(p, n);
      if (w + cw > x) { // the nearer edge of this character
        bool before = x - w < w + cw - x;
        *actual_x = (int)std::lround(before ? w : w + cw);
        return before ? off : off + (size_t)n;
      }
      w += cw;
    }
    p += n;
  }
  if (split && w > x && space != SIZE_MAX) {
    *actual_x = (int)std::lround(space_w);
    return space;
  }
  *actual_x = (int)std::lround(w);
  return len;
}

} // extern "C"
