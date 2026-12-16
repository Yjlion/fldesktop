// fl-panel: the notification bell (history and do not disturb of the
// notification server, which runs in the panel: fld/notify_server.h)
#include "fld/i18n.h"
#include <FL/Fl_Box.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Scroll.H>
#include <FL/fl_draw.H>

#include <algorithm>
#include <ctime>
#include <unistd.h>

#include <ctime>
#include <string>
#include <vector>

#include "fld/icons.h"
#include "fld/notify.h"
#include "fld/util.h"
#include "fld/widgets.h"
#include "panel.h"

namespace {

// The bell with a dot when there are unseen notifications.
class BellButton : public fld::FlatButton {
public:
  using fld::FlatButton::FlatButton;
  int unseen = 0;
  bool dnd = false;
protected:
  void draw() override {
    fld::FlatButton::draw();
    if (unseen > 0 && !dnd) {
      int r = 7;
      int cx = x() + w() - 10, cy = y() + 9;
      fl_color(fld::palette().accent);
      fl_pie(cx - r / 2 - 1, cy - r / 2 - 1, r + 2, r + 2, 0, 360);
    }
  }
};

BellButton *g_bell = nullptr;
std::vector<fld::HistoryEntry> g_list;
bool g_dnd = false, g_available = false;
uint32_t g_seen_id = 0; // newest id the user has seen in the popup
bool g_first = true;

void update_button() {
  int unseen = 0;
  for (auto &e : g_list)
    if (e.id > g_seen_id) unseen++;
  g_bell->unseen = unseen;
  g_bell->dnd = g_dnd;
  Fl_Color fg = panel_fg();
  Fl_Image *img = g_dnd ? fld::symbolic_icon("notifications-disabled", 18, fg)
                        : fld::symbolic_icon("preferences-system-notifications", 18, fg);
  g_bell->icon_image(img);
  if (!img) g_bell->copy_label(g_dnd ? _("Off") : "!");
  std::string tip = g_dnd ? std::string(_("Do not disturb")) : unseen ? fld::format(P_("%s new notification", "%s new notifications", unseen), {std::to_string(unseen)}) : std::string(_("Notifications"));
  g_bell->copy_tooltip(tip.c_str());
  bool vis = g_available;
  if (vis != (bool)g_bell->visible()) {
    vis ? g_bell->show() : g_bell->hide();
    relayout();
  }
  g_bell->redraw();
}

void refresh() {
  fld::NotifyHistory::get().fetch([](const std::vector<fld::HistoryEntry> &list, bool dnd, bool ok) {
    g_list = list;
    g_dnd = dnd;
    g_available = ok;
    if (g_first) {
      // notifications from before the panel started are not "new"
      for (auto &e : g_list) g_seen_id = std::max(g_seen_id, e.id);
      g_first = false;
    }
    update_button();
  });
}

std::string time_ago(int64_t t) {
  time_t now = time(nullptr);
  long d = (long)(now - t);
  if (d < 60) return "now";
  if (d < 3600) return std::to_string(d / 60) + " min ago";
  struct tm a, b;
  time_t tt = (time_t)t;
  localtime_r(&tt, &a);
  localtime_r(&now, &b);
  if (a.tm_yday == b.tm_yday && a.tm_year == b.tm_year) return fld::format_time(tt, "%H:%M");
  return fld::format_time(tt, "%d %b %H:%M");
}

// one history entry in the popup
class EntryBox : public Fl_Widget {
public:
  fld::HistoryEntry e;
  EntryBox(int X, int Y, int W, int H, const fld::HistoryEntry &en) : Fl_Widget(X, Y, W, H), e(en) {}
  static int height_for(const fld::HistoryEntry &e, int W) {
    int tw = W - 40 - 30, h = 8;
    fl_font(FL_HELVETICA_BOLD, 13);
    int w1 = tw, h1 = 0;
    fl_measure(e.summary.c_str(), w1, h1, 0);
    h += h1;
    if (!e.body.empty()) {
      fl_font(FL_HELVETICA, 12);
      int w2 = tw, h2 = 0;
      fl_measure(e.body.c_str(), w2, h2, 0);
      h += 2 + std::min(h2, 4 * 16);
    }
    h += 16 + 8; // time line
    return std::max(h, 48);
  }
  void draw() override {
    const fld::Palette &p = fld::palette();
    fl_color(p.bg2);
    fl_rectf(x(), y(), w(), h());
    fl_color(p.border);
    fl_xyline(x() + 8, y() + h() - 1, x() + w() - 8);
    Fl_Image *ic = nullptr;
    if (!e.icon.empty() && e.icon[0] == '/') ic = nullptr; // paths: not cached here
    else if (!e.icon.empty()) ic = fld::icon(e.icon, 24);
    if (!ic) ic = fld::icon_first({"dialog-information", "preferences-system-notifications"}, 24);
    if (ic) ic->draw(x() + 8, y() + 8);
    int tx = x() + 40, tw = w() - 40 - 30, ty = y() + 8;
    fl_color(p.fg);
    fl_font(FL_HELVETICA_BOLD, 13);
    int w1 = tw, h1 = 0;
    fl_measure(e.summary.c_str(), w1, h1, 0);
    fl_draw(e.summary.c_str(), tx, ty, tw, h1, FL_ALIGN_LEFT | FL_ALIGN_TOP | FL_ALIGN_WRAP | FL_ALIGN_INSIDE, nullptr, 0);
    ty += h1 + 2;
    if (!e.body.empty()) {
      fl_font(FL_HELVETICA, 12);
      int w2 = tw, h2 = 0;
      fl_measure(e.body.c_str(), w2, h2, 0);
      h2 = std::min(h2, 4 * 16);
      fl_push_clip(tx, ty, tw, h2);
      fl_color(p.fg_dim);
      fl_draw(e.body.c_str(), tx, ty, tw, h2, FL_ALIGN_LEFT | FL_ALIGN_TOP | FL_ALIGN_WRAP | FL_ALIGN_INSIDE, nullptr, 0);
      fl_pop_clip();
      ty += h2;
    }
    fl_font(FL_HELVETICA, 11);
    fl_color(p.fg_dim);
    std::string meta = e.app.empty() ? time_ago(e.time) : e.app + " · " + time_ago(e.time);
    fl_draw(meta.c_str(), tx, ty + 2, tw, 16, FL_ALIGN_LEFT | FL_ALIGN_INSIDE, nullptr, 0);
    // remove cross
    int cx = x() + w() - 22, cy = y() + 10;
    fl_color(p.fg_dim);
    fl_line(cx, cy, cx + 8, cy + 8);
    fl_line(cx + 8, cy, cx, cy + 8);
  }
  int handle(int ev) override {
    if (ev == FL_PUSH) return 1;
    if (ev == FL_RELEASE) {
      int cx = x() + w() - 22, cy = y() + 10;
      if (Fl::event_x() >= cx - 6 && Fl::event_x() <= cx + 14 && Fl::event_y() >= cy - 6 && Fl::event_y() <= cy + 14) {
        fld::NotifyHistory::get().remove(e.id);
        g_list.erase(std::remove_if(g_list.begin(), g_list.end(), [this](auto &x) { return x.id == e.id; }), g_list.end());
        hide();
        // move the entries below up
        Fl_Group *gp = parent();
        int my = y(), mh = h();
        for (int i = 0; i < gp->children(); i++) {
          Fl_Widget *c = gp->child(i);
          if (c->visible() && c->y() > my && c != this) c->position(c->x(), c->y() - mh);
        }
        gp->redraw();
        update_button();
      }
      return 1;
    }
    return 0;
  }
};

// Do not disturb for a while: the end in $XDG_RUNTIME_DIR (it outlasts a
// panel restart, not the session)
std::string dnd_until_path() { return fld::getenv_or("XDG_RUNTIME_DIR", "/tmp") + "/fl-panel-dnd-until"; }

void dnd_check(void *) {
  std::string s;
  if (!fld::read_file(dnd_until_path(), s)) return;
  time_t until = (time_t)atoll(s.c_str());
  if (until && time(nullptr) >= until) {
    unlink(dnd_until_path().c_str());
    g_dnd = false;
    fld::NotifyHistory::get().set_dnd(false);
    update_button();
    return;
  }
  Fl::repeat_timeout(30, dnd_check);
}

void set_dnd(bool on, time_t until) {
  g_dnd = on;
  fld::NotifyHistory::get().set_dnd(on);
  if (on && until) {
    fld::write_file(dnd_until_path(), std::to_string((long long)until));
    Fl::remove_timeout(dnd_check);
    Fl::add_timeout(30, dnd_check);
  } else {
    unlink(dnd_until_path().c_str());
    Fl::remove_timeout(dnd_check);
  }
  update_button();
}

time_t tomorrow_morning() {
  time_t now = time(nullptr);
  struct tm tm;
  localtime_r(&now, &tm);
  tm.tm_mday += 1;
  tm.tm_hour = 7;
  tm.tm_min = 0;
  tm.tm_sec = 0;
  tm.tm_isdst = -1;
  return mktime(&tm);
}

// a program's notifications in the popup: its name, how many, and a cross
// that clears them all
class GroupHeader : public Fl_Widget {
public:
  std::string app;
  int count;
  GroupHeader(int X, int Y, int W, const std::string &a, int n) : Fl_Widget(X, Y, W, 26), app(a), count(n) {}
  void draw() override {
    const fld::Palette &p = fld::palette();
    fl_color(fl_color_average(p.bg2, p.fg, 0.92f));
    fl_rectf(x(), y(), w(), h());
    fl_color(p.fg_dim);
    fl_font(FL_HELVETICA_BOLD, 12);
    std::string l = (app.empty() ? std::string(_("Other")) : app) + (count > 1 ? "  (" + std::to_string(count) + ")" : "");
    fl_draw(fld::escape_at(l).c_str(), x() + 10, y(), w() - 40, h(), FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP);
    if (count > 1) {
      int cx = x() + w() - 22, cy = y() + 9;
      fl_line(cx, cy, cx + 8, cy + 8);
      fl_line(cx + 8, cy, cx, cy + 8);
    }
  }
  int handle(int ev) override {
    if (ev == FL_PUSH) return 1;
    if (ev == FL_RELEASE && count > 1 && Fl::event_x() >= x() + w() - 30) {
      for (auto &e : std::vector<fld::HistoryEntry>(g_list))
        if (e.app == app) fld::NotifyHistory::get().remove(e.id);
      g_list.erase(std::remove_if(g_list.begin(), g_list.end(), [this](auto &x) { return x.app == app; }), g_list.end());
      update_button();
      window()->hide(); // shown again by the next click, without them
      return 1;
    }
    return 0;
  }
};

// the history by program: the one with the newest notification first, and
// its notifications newest first
std::vector<std::pair<std::string, std::vector<const fld::HistoryEntry *>>> grouped() {
  std::vector<std::pair<std::string, std::vector<const fld::HistoryEntry *>>> g;
  for (auto &e : g_list) { // newest first already
    auto it = std::find_if(g.begin(), g.end(), [&](auto &x) { return x.first == e.app; });
    if (it == g.end()) g.push_back({e.app, {&e}});
    else it->second.push_back(&e);
  }
  return g;
}

void bell_cb(Fl_Widget *w, void *) {
  if (panel_popup_toggle(w)) return; // open: a second click closes it
  const int W = 360;
  auto groups = grouped();
  // headers only when more than one program has something
  bool headers = groups.size() > 1;
  int list_h = 0;
  for (auto &e : g_list) list_h += EntryBox::height_for(e, W - 18);
  if (headers) list_h += 26 * (int)groups.size();
  int H = 44 + std::max(60, std::min(440, list_h)) + 1;
  PanelPopup pop(W, H);
  const fld::Palette &p = fld::palette();
  Fl_Box *title = new Fl_Box(10, 8, 140, 28, _("Notifications"));
  title->labelfont(FL_HELVETICA_BOLD);
  title->labelsize(14);
  title->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
  Fl_Check_Button *dnd = new fld::CheckButton(140, 8, 130, 28, _("Do not disturb"));
  dnd->labelsize(12);
  dnd->value(g_dnd);
  dnd->callback([](Fl_Widget *b, void *) { set_dnd(((Fl_Check_Button *)b)->value(), 0); });
  Fl_Button *clear = new Fl_Button(W - 82, 9, 72, 26, _("Clear all"));
  clear->labelsize(12);
  clear->callback([](Fl_Widget *b, void *) {
    fld::NotifyHistory::get().clear();
    g_list.clear();
    update_button();
    b->window()->hide();
  });
  if (g_list.empty()) clear->deactivate();
  Fl_Scroll *sc = new Fl_Scroll(1, 44, W - 2, H - 45);
  sc->type(Fl_Scroll::VERTICAL);
  sc->box(FL_FLAT_BOX);
  sc->color(p.bg2);
  if (g_list.empty()) {
    Fl_Box *none = new Fl_Box(1, 44, W - 2, 60, _("No notifications"));
    none->labelcolor(p.fg_dim);
    none->labelsize(13);
  }
  int y = 44;
  for (auto &g : groups) {
    if (headers) {
      new GroupHeader(1, y, W - 18, g.first, (int)g.second.size());
      y += 26;
    }
    for (auto *e : g.second) {
      int h = EntryBox::height_for(*e, W - 18);
      new EntryBox(1, y, W - 18, h, *e);
      y += h;
    }
  }
  sc->end();
  pop.end();
  for (auto &e : g_list) g_seen_id = std::max(g_seen_id, e.id);
  update_button();
  pop.popup_at(w, false);
}

} // namespace

bool dnd_on() { return g_dnd; }
void dnd_set(bool on) { set_dnd(on, 0); }

void dnd_menu_items(fld::Menu &m) {
  m.toggle(_("Do Not Disturb"), g_dnd, [] { set_dnd(!g_dnd, 0); });
  if (!g_dnd) {
    m.item(_("Do Not Disturb for 1 Hour"), [] { set_dnd(true, time(nullptr) + 3600); });
    m.item(_("Do Not Disturb Until Tomorrow"), [] { set_dnd(true, tomorrow_morning()); });
  }
}

fld::FlatButton *notify_indicator_create() {
  g_bell = new BellButton(0, 0, 34, PANEL_H - 4);
  g_bell->color(panel_bg());
  g_bell->labelcolor(panel_fg());
  g_bell->hover_color(panel_hover());
  g_bell->callback(bell_cb);
  panel_context_menu(g_bell, [](fld::Menu &m) {
    dnd_menu_items(m);
    m.item(_("Clear All"), [] {
      fld::NotifyHistory::get().clear();
      g_list.clear();
      update_button();
    }, g_list.empty() ? FL_MENU_INACTIVE : 0).divider();
    m.item(_("Notification Settings…"), [] { fld::spawn({"fl-settings", "notifications"}); });
  });
  g_bell->hide();
  fld::NotifyHistory::get().on_changed = refresh;
  fld::NotifyHistory::get().start();
  refresh();
  // a timed do not disturb from before a restart
  Fl::add_timeout(1, dnd_check);
  return g_bell;
}
