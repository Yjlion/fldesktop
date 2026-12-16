// fldesktop's FLTK front end for NetSurf: the windows the core draws itself
// through its corewindow interface. History, Bookmarks and Cookies are
// NetSurf's treeviews; page info (the certificate, cookies and security of
// a page) and the local history (the back and forward tree of a tab)
// belong to one page. The core draws them with the same plotters as pages
// (view.cpp); gui.c holds the core's side (nsfl_cw_*).
//
// SPDX-License-Identifier: GPL-2.0-only
#include "nsfl.h"

#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Scrollbar.H>
#include <FL/fl_draw.H>

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <vector>

#include "nsfl_c.h"

namespace nsfl {

namespace {

// the area the core draws one core window into, with scroll bars
class CoreView : public Fl_Group {
public:
  int kind;
  void *session = nullptr;
  View *page = nullptr;          // local history, page info: the page they show
  std::function<void()> on_done; // a click that did something (page info, local history)
  std::function<void()> on_close; // Escape that the core had no use for
  bool invalidated = false;       // the core asked for a redraw (see Escape)
  int extent_w = 0, extent_h = 0;
  int mouse_state = 0, press_x = 0, press_y = 0;
  bool dragged = false;
  Fl_Scrollbar *vbar, *hbar;

  CoreView(int x, int y, int w, int h, int k) : Fl_Group(x, y, w, h), kind(k) {
    box(FL_FLAT_BOX);
    color(FL_WHITE);
    int sb = Fl::scrollbar_size();
    vbar = new Fl_Scrollbar(x + w - sb, y, sb, h);
    vbar->type(FL_VERTICAL);
    vbar->callback([](Fl_Widget *, void *d) { ((CoreView *)d)->redraw(); }, this);
    hbar = new Fl_Scrollbar(x, y + h - sb, w, sb);
    hbar->type(FL_HORIZONTAL);
    hbar->callback([](Fl_Widget *, void *d) { ((CoreView *)d)->redraw(); }, this);
    vbar->hide();
    hbar->hide();
    end();
  }

  ~CoreView() override {
    Fl::remove_timeout(done_cb, this);
    Fl::remove_timeout(close_cb, this);
    finish();
  }

  static void done_cb(void *d) {
    CoreView *cv = (CoreView *)d;
    if (cv->on_done) cv->on_done();
  }
  static void close_cb(void *d) {
    CoreView *cv = (CoreView *)d;
    if (cv->on_close) cv->on_close();
  }

  bool start(struct browser_window *bw) {
    session = nsfl_cw_open(kind, this, bw);
    return session != nullptr;
  }

  void finish() {
    if (!session) return;
    void *s = session;
    session = nullptr;
    nsfl_cw_close(kind, s);
  }

  int area_w() const { return w() - (vbar->visible() ? Fl::scrollbar_size() : 0); }
  int area_h() const { return h() - (hbar->visible() ? Fl::scrollbar_size() : 0); }
  int scroll_x() const { return hbar->visible() ? (int)hbar->value() : 0; }
  int scroll_y() const { return vbar->visible() ? (int)vbar->value() : 0; }

  void layout_bars() {
    int sb = Fl::scrollbar_size();
    bool hz = extent_w > w();
    bool v = extent_h > h() - (hz ? sb : 0);
    if (v && !hz) hz = extent_w > w() - sb;
    int cw = w() - (v ? sb : 0), ch = h() - (hz ? sb : 0);
    vbar->resize(x() + cw, y(), sb, ch);
    hbar->resize(x(), y() + ch, cw, sb);
    int sx = (int)hbar->value(), sy = (int)vbar->value();
    if (v) {
      vbar->show();
      vbar->value(std::max(0, std::min(sy, extent_h - ch)), ch, 0, std::max(extent_h, ch));
      vbar->linesize(24);
    } else {
      vbar->value(0, 1, 0, 1);
      vbar->hide();
    }
    if (hz) {
      hbar->show();
      hbar->value(std::max(0, std::min(sx, extent_w - cw)), cw, 0, std::max(extent_w, cw));
      hbar->linesize(24);
    } else {
      hbar->value(0, 1, 0, 1);
      hbar->hide();
    }
    redraw();
  }

  void scroll_to(int sx, int sy) {
    sx = std::max(0, std::min(sx, extent_w - area_w()));
    sy = std::max(0, std::min(sy, extent_h - area_h()));
    if (hbar->visible()) hbar->value(sx);
    if (vbar->visible()) vbar->value(sy);
    redraw();
  }

  void resize(int X, int Y, int W, int H) override {
    Fl_Widget::resize(X, Y, W, H);
    layout_bars();
  }

  void draw() override {
    int aw = area_w(), ah = area_h();
    int cx, cy, cw, ch;
    fl_clip_box(x(), y(), aw, ah, cx, cy, cw, ch);
    fl_push_clip(cx, cy, cw, ch);
    fl_color(FL_WHITE);
    fl_rectf(cx, cy, cw, ch);
    if (session && cw > 0 && ch > 0) {
      int ox = x() - scroll_x(), oy = y() - scroll_y();
      draw_area_begin(cx, cy, cw, ch);
      nsfl_cw_redraw(kind, session, ox, oy, cx - ox, cy - oy, cx - ox + cw, cy - oy + ch);
      draw_area_end();
    }
    fl_pop_clip();
    if (vbar->visible()) draw_child(*vbar);
    if (hbar->visible()) draw_child(*hbar);
    if (vbar->visible() && hbar->visible()) { // the corner between the bars
      fl_color(FL_BACKGROUND_COLOR);
      fl_rectf(x() + aw, y() + ah, w() - aw, h() - ah);
    }
  }

  int mods() const {
    int m = 0;
    if (Fl::event_state(FL_SHIFT)) m |= NSFL_MOUSE_MOD_1;
    if (Fl::event_state(FL_CTRL)) m |= NSFL_MOUSE_MOD_2;
    if (Fl::event_state(FL_ALT)) m |= NSFL_MOUSE_MOD_3;
    return m;
  }
  int doc_x() const { return Fl::event_x() - x() + scroll_x(); }
  int doc_y() const { return Fl::event_y() - y() + scroll_y(); }

  void mouse(int state, int x, int y) {
    if (session && nsfl_cw_mouse(kind, session, state, x, y) && on_done)
      Fl::add_timeout(0, done_cb, this); // not from inside the core's call
  }

  bool key(int k) {
    bool ctrl = Fl::event_state(FL_CTRL);
    uint32_t code = 0;
    switch (k) {
    case FL_BackSpace: code = NSFL_KEY_DELETE_LEFT; break;
    case FL_Delete: code = NSFL_KEY_DELETE_RIGHT; break;
    case FL_Enter:
    case FL_KP_Enter: code = NSFL_KEY_CR; break;
    case FL_Escape: code = NSFL_KEY_ESCAPE; break;
    case FL_Left: code = NSFL_KEY_LEFT; break;
    case FL_Right: code = NSFL_KEY_RIGHT; break;
    case FL_Up: code = NSFL_KEY_UP; break;
    case FL_Down: code = NSFL_KEY_DOWN; break;
    case FL_Home: code = ctrl ? NSFL_KEY_TEXT_START : NSFL_KEY_LINE_START; break;
    case FL_End: code = ctrl ? NSFL_KEY_TEXT_END : NSFL_KEY_LINE_END; break;
    case FL_Page_Up: code = NSFL_KEY_PAGE_UP; break;
    case FL_Page_Down: code = NSFL_KEY_PAGE_DOWN; break;
    default: break;
    }
    if (ctrl) {
      if (k == 'a') code = NSFL_KEY_SELECT_ALL;
      else if (k == 'c') code = NSFL_KEY_COPY_SELECTION;
      else if (!code) return false;
    }
    if (code) return nsfl_cw_key(kind, session, code);
    // typed text: renaming a bookmark or folder
    const char *t = Fl::event_text();
    int len = Fl::event_length();
    if (len <= 0 || (unsigned char)t[0] < 32) return false;
    bool used = false;
    for (const char *p = t, *e = t + len; p < e;) {
      int n;
      unsigned c = fl_utf8decode(p, e, &n);
      if (n < 1) break;
      used |= nsfl_cw_key(kind, session, c);
      p += n;
    }
    return used;
  }

  int handle(int e) override {
    if ((e == FL_PUSH || e == FL_DRAG || e == FL_RELEASE || e == FL_MOUSEWHEEL) &&
        ((vbar->visible() && Fl::event_inside(vbar)) || (hbar->visible() && Fl::event_inside(hbar))) &&
        mouse_state == 0)
      return Fl_Group::handle(e);
    if (!session) return Fl_Group::handle(e);
    switch (e) {
    case FL_ENTER:
    case FL_FOCUS:
    case FL_UNFOCUS: return 1;
    case FL_MOVE: mouse(mods(), doc_x(), doc_y()); return 1;
    case FL_PUSH: {
      if (Fl::focus() != this) take_focus();
      int b = Fl::event_button();
      if (b != 1 && b != 2) return 1;
      press_x = doc_x(), press_y = doc_y();
      mouse_state = b == 1 ? NSFL_MOUSE_PRESS_1 : NSFL_MOUSE_PRESS_2;
      if (Fl::event_clicks() == 1) mouse_state |= NSFL_MOUSE_DOUBLE_CLICK;
      else if (Fl::event_clicks() >= 2) mouse_state |= NSFL_MOUSE_TRIPLE_CLICK;
      mouse_state |= mods();
      dragged = false;
      mouse(mouse_state, press_x, press_y);
      return 1;
    }
    case FL_DRAG: {
      int x = doc_x(), y = doc_y();
      if (!dragged && std::abs(x - press_x) < 5 && std::abs(y - press_y) < 5) return 1;
      if (!dragged) {
        dragged = true;
        if (mouse_state & NSFL_MOUSE_PRESS_1) {
          mouse(NSFL_MOUSE_DRAG_1, press_x, press_y);
          mouse_state ^= NSFL_MOUSE_PRESS_1 | NSFL_MOUSE_HOLDING_1;
        } else if (mouse_state & NSFL_MOUSE_PRESS_2) {
          mouse(NSFL_MOUSE_DRAG_2, press_x, press_y);
          mouse_state ^= NSFL_MOUSE_PRESS_2 | NSFL_MOUSE_HOLDING_2;
        }
        mouse_state |= NSFL_MOUSE_DRAG_ON;
      }
      mouse_state = (mouse_state & ~(NSFL_MOUSE_MOD_1 | NSFL_MOUSE_MOD_2 | NSFL_MOUSE_MOD_3)) | mods();
      mouse(mouse_state, x, y);
      return 1;
    }
    case FL_RELEASE: {
      int s = mouse_state;
      if (s & NSFL_MOUSE_PRESS_1) s ^= NSFL_MOUSE_PRESS_1 | NSFL_MOUSE_CLICK_1;
      else if (s & NSFL_MOUSE_PRESS_2) s ^= NSFL_MOUSE_PRESS_2 | NSFL_MOUSE_CLICK_2;
      s = (s & ~(NSFL_MOUSE_MOD_1 | NSFL_MOUSE_MOD_2 | NSFL_MOUSE_MOD_3)) | mods();
      mouse_state = 0;
      if (s & (NSFL_MOUSE_CLICK_1 | NSFL_MOUSE_CLICK_2)) mouse(s, doc_x(), doc_y());
      else mouse(0, doc_x(), doc_y()); // the end of a drag
      return 1;
    }
    case FL_MOUSEWHEEL:
      scroll_to(scroll_x() + Fl::event_dx() * 48, scroll_y() + Fl::event_dy() * 48);
      return 1;
    case FL_KEYBOARD:
      if (Fl::event_key() == FL_Escape && !Fl::event_state(FL_SHIFT | FL_CTRL | FL_ALT)) {
        // Escape ends an edit or a search, or clears the selection; when
        // there was none of these the window closes
        invalidated = false;
        nsfl_cw_key(kind, session, NSFL_KEY_ESCAPE);
        if (!invalidated && on_close) Fl::add_timeout(0, close_cb, this);
        return 1;
      }
      return key(Fl::event_key()) ? 1 : 0;
    default: return Fl_Group::handle(e);
    }
  }
};

// the open core windows: their widget is the core's handle
std::vector<CoreView *> g_views;

CoreView *find_view(void *cw) {
  auto it = std::find(g_views.begin(), g_views.end(), (CoreView *)cw);
  return it == g_views.end() ? nullptr : *it;
}

class CoreWin;
// the windows that exist once
CoreWin *g_history = nullptr, *g_bookmarks = nullptr, *g_cookies = nullptr;

// a window around one core view: a tool row above it (may be empty)
class CoreWin : public Fl_Double_Window {
public:
  CoreView *cv = nullptr;
  Fl_Group *tools = nullptr;
  int tools_h;

  CoreWin(int W, int H, const char *title, int kind, int tool_h) : Fl_Double_Window(W, H, title), tools_h(tool_h) {
    if (tool_h > 0) {
      tools = new Fl_Group(0, 0, W, tool_h);
      tools->end();
    }
    cv = new CoreView(0, tool_h, W, H - tool_h, kind);
    cv->on_close = [this] { close(); };
    end();
    resizable(cv);
    g_views.push_back(cv);
  }

  ~CoreWin() override {
    for (CoreWin **slot : {&g_history, &g_bookmarks, &g_cookies})
      if (*slot == this) *slot = nullptr;
    g_views.erase(std::remove(g_views.begin(), g_views.end(), cv), g_views.end());
    cv->finish();
  }

  // a button in the tool row, from the left
  Fl_Button *tool(const char *label, std::function<void()> fn) {
    int x = 6;
    for (int i = 0; i < tools->children(); i++) x = std::max(x, tools->child(i)->x() + tools->child(i)->w() + 4);
    fl_font(FL_HELVETICA, FL_NORMAL_SIZE);
    int w = (int)fl_width(label) + 20;
    tools->begin();
    auto *b = new Fl_Button(x, 5, w, tools_h - 10, label);
    tools->end();
    auto *f = new std::function<void()>(std::move(fn));
    b->callback([](Fl_Widget *, void *d) { (*(std::function<void()> *)d)(); }, f);
    return b;
  }

  int handle(int e) override {
    if (e == FL_SHORTCUT && Fl::event_key() == FL_Escape) {
      close();
      return 1;
    }
    if (e == FL_SHORTCUT && Fl::event_state(FL_CTRL) && Fl::event_key() == 'w') {
      close();
      return 1;
    }
    return Fl_Double_Window::handle(e);
  }

  void close() {
    if (closing) return;
    closing = true;
    hide();
    Fl::delete_widget(this);
  }
  bool closing = false;

  void hide() override {
    cv->finish(); // the core's part goes with the window
    Fl_Double_Window::hide();
  }

  void open() {
    if (!cv->session) return;
    callback([](Fl_Widget *w, void *) { ((CoreWin *)w)->close(); });
    show();
    cv->take_focus();
  }
};

// opens one of the windows that exist once, or brings it up
CoreWin *open_tree(CoreWin *&slot, const char *title, int kind, std::function<void(CoreWin *)> tools) {
  if (slot && !slot->closing) {
    slot->show();
    return slot;
  }
  auto *w = new CoreWin(560, 520, title, kind, 36);
  tools(w);
  w->size_range(320, 200);
  if (!w->cv->start(nullptr)) {
    delete w;
    return nullptr;
  }
  slot = w;
  w->open();
  return w;
}

void tree_buttons(CoreWin *w, int kind) {
  w->tool("Expand All", [kind] { nsfl_cw_tree(kind, 1, 0); });
  w->tool("Collapse All", [kind] { nsfl_cw_tree(kind, 0, 0); });
  w->tool("Delete", [w] {
    nsfl_cw_key(w->cv->kind, w->cv->session, NSFL_KEY_DELETE_LEFT);
    w->cv->take_focus();
  });
}

// the windows of one page: they close when the page goes
CoreWin *open_page_window(View *v, const char *title, int kind, int W, int H) {
  if (!v || !v->bw) return nullptr;
  for (CoreView *cv : g_views)
    if (cv->page == v && cv->kind == kind) {
      cv->window()->show();
      return (CoreWin *)cv->window();
    }
  auto *w = new CoreWin(W, H, title, kind, 0);
  w->cv->page = v;
  if (!w->cv->start(v->bw)) {
    delete w;
    return nullptr;
  }
  int cw = 0, ch = 0;
  if (nsfl_cw_size(kind, w->cv->session, &cw, &ch) && cw > 0 && ch > 0) {
    // as large as the content, within the screen
    int sx, sy, sw, sh;
    Fl::screen_work_area(sx, sy, sw, sh);
    w->size(std::max(240, std::min(cw, sw - 80)), std::max(80, std::min(ch, sh - 120)));
  }
  w->cv->on_done = [w] { w->close(); };
  if (Fl_Window *top = v->top_window()) {
    w->position(top->x() + std::max(0, (top->w() - w->w()) / 2), top->y() + 80);
  }
  w->set_non_modal();
  w->open();
  return w;
}

} // namespace

void show_history() {
  open_tree(g_history, "History", NSFL_CW_HISTORY, [](CoreWin *w) { tree_buttons(w, NSFL_CW_HISTORY); });
}

void show_bookmarks() {
  open_tree(g_bookmarks, "Bookmarks", NSFL_CW_BOOKMARKS, [](CoreWin *w) {
    tree_buttons(w, NSFL_CW_BOOKMARKS);
    w->tool("New Folder", [w] {
      nsfl_bookmarks_add_folder();
      w->cv->take_focus();
    });
    w->tool("Rename", [w] {
      nsfl_bookmarks_edit();
      w->cv->take_focus();
    });
  });
}

void show_cookies(const std::string &search) {
  static Fl_Input *s_search = nullptr;
  bool fresh = !(g_cookies && g_cookies->shown());
  CoreWin *w = open_tree(g_cookies, "Cookies", NSFL_CW_COOKIES, [](CoreWin *w) {
    tree_buttons(w, NSFL_CW_COOKIES);
    w->tools->begin();
    int x = w->tools->child(w->tools->children() - 1)->x() + w->tools->child(w->tools->children() - 1)->w() + 12;
    s_search = new Fl_Input(x, 5, std::max(120, w->w() - x - 8), 26);
    s_search->tooltip("Show the cookies of sites that contain this");
    s_search->when(FL_WHEN_CHANGED);
    s_search->callback([](Fl_Widget *i, void *) { nsfl_cookies_search(((Fl_Input *)i)->value()); });
    w->tools->resizable(s_search);
    w->tools->end();
  });
  if (!w) return;
  if (fresh || !search.empty()) {
    s_search->value(search.c_str());
    nsfl_cookies_search(search.c_str());
  }
}

void show_local_history(View *v) { open_page_window(v, "Back and Forward", NSFL_CW_LOCAL_HISTORY, 480, 240); }

void show_page_info(View *v) { open_page_window(v, "Page Information", NSFL_CW_PAGE_INFO, 420, 200); }

void close_core_windows(View *v) {
  std::vector<CoreView *> all = g_views;
  for (CoreView *cv : all)
    if (cv->page == v) {
      cv->finish();
      ((CoreWin *)cv->window())->close();
    }
}

PageState page_state(View *v) {
  if (!v || !v->bw) return PageState::Internal;
  switch (nsfl_bw_page_state(v->bw)) {
  case NSFL_PAGE_LOCAL: return PageState::Local;
  case NSFL_PAGE_INSECURE: return PageState::Insecure;
  case NSFL_PAGE_WARNING: return PageState::Warning;
  case NSFL_PAGE_SECURE: return PageState::Secure;
  default: return PageState::Internal;
  }
}

bool bookmarked(View *v) { return v && v->bw && nsfl_bw_bookmarked(v->bw); }

bool bookmark(View *v, bool add) {
  if (!v || !v->bw) return false;
  bool ok = nsfl_bw_bookmark(v->bw, add ? 1 : 0) == 0;
  if (ok && g_bookmarks) g_bookmarks->cv->redraw();
  return ok;
}

} // namespace nsfl

// ---------------------------------------------------------------------------
// the core's side of a core window (nsfl_c.h)

using nsfl::find_view;

void nsfl_cw_invalidate(void *cw, int all, int x0, int y0, int x1, int y1) {
  auto *cv = find_view(cw);
  if (!cv) return;
  cv->invalidated = true;
  if (all) {
    cv->redraw();
    return;
  }
  int ox = cv->x() - cv->scroll_x(), oy = cv->y() - cv->scroll_y();
  int ax = std::max(cv->x(), ox + x0), ay = std::max(cv->y(), oy + y0);
  int bx = std::min(cv->x() + cv->area_w(), ox + x1), by = std::min(cv->y() + cv->area_h(), oy + y1);
  if (bx > ax && by > ay) cv->damage(FL_DAMAGE_ALL, ax, ay, bx - ax, by - ay);
}

void nsfl_cw_update_size(void *cw, int w, int h) {
  auto *cv = find_view(cw);
  if (!cv) return;
  cv->extent_w = w < 0 ? 0 : w;
  cv->extent_h = h < 0 ? 0 : h;
  cv->layout_bars();
}

void nsfl_cw_set_scroll(void *cw, int x, int y) {
  if (auto *cv = find_view(cw)) cv->scroll_to(x, y);
}

void nsfl_cw_get_scroll(void *cw, int *x, int *y) {
  auto *cv = find_view(cw);
  *x = cv ? cv->scroll_x() : 0;
  *y = cv ? cv->scroll_y() : 0;
}

void nsfl_cw_get_dimensions(void *cw, int *w, int *h) {
  auto *cv = find_view(cw);
  *w = cv ? cv->area_w() : 0;
  *h = cv ? cv->area_h() : 0;
}

void nsfl_cookies_show(const char *search) { nsfl::show_cookies(search ? search : ""); }
