// fl-panel: the clock, its calendar and menu, and the battery
//
// A borderless FLTK window with app_id "fldesktop.panel"; fl-wm pins it to the
// bottom (or top) edge of the primary output and reserves its height. The
// task list comes from the wlr-foreign-toplevel-management protocol.
#include "fld/i18n.h"
#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Menu_Item.H>
#include <FL/Fl_Slider.H>
#include <FL/fl_ask.H>
#include <FL/fl_draw.H>
#include <FL/platform.H>

#include <wayland-client.h>
#include "wlr-foreign-toplevel-management-unstable-v1-client-protocol.h"

#include <algorithm>
#include <cmath>
#include <csignal>
#include <cstring>
#include <ctime>
#include <langinfo.h>
#include <locale.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "fld/config_watch.h"
#include "fld/menus.h"
#include "fld/session.h"
#include "fld/desktop_entry.h"
#include "fld/icons.h"
#include "fld/ini.h"
#include "fld/layer_shell.h"
#include "fld/theme.h"
#include "fld/util.h"
#include "fld/widgets.h"
#include "applet_loader.h"
#include "panel.h"
#include "panel_app.h"

static locale_t time_locale() {
  static locale_t loc = [] {
    locale_t l = newlocale(LC_TIME_MASK, "", (locale_t)0);
    return l ? l : newlocale(LC_TIME_MASK, "C", (locale_t)0);
  }();
  return loc;
}

// The first day of the week, 0 = Sunday: Sunday in en_US, Monday in most of
// Europe (glibc's first_weekday and week origin, as GTK reads them)
static int first_weekday() {
#ifdef __GLIBC__
  locale_t loc = time_locale();
  if (!loc) return 1;
  int first = nl_langinfo_l(_NL_TIME_FIRST_WEEKDAY, loc)[0]; // 1 = the origin's day
  union { unsigned int word; char *string; } origin;
  origin.string = nl_langinfo_l(_NL_TIME_WEEK_1STDAY, loc);
  int origin_day = origin.word == 19971201 ? 1 : 0; // 1997-11-30 was a Sunday
  if (first < 1 || first > 7) return 1;
  return (origin_day + first - 1) % 7;
#else
  return 1;
#endif
}

class Calendar : public Fl_Widget {
public:
  int year, month; // month 0-11
  Calendar(int x, int y, int w, int h) : Fl_Widget(x, y, w, h) {
    time_t now = time(nullptr);
    struct tm tm;
    localtime_r(&now, &tm);
    year = tm.tm_year + 1900;
    month = tm.tm_mon;
  }
  void step(int d) {
    month += d;
    while (month < 0) { month += 12; year--; }
    while (month > 11) { month -= 12; year++; }
    redraw();
  }
  void draw() override {
    const fld::Palette &p = fld::palette();
    fl_color(p.bg2);
    fl_rectf(x(), y(), w(), h());
    struct tm tm{};
    tm.tm_year = year - 1900;
    tm.tm_mon = month;
    tm.tm_mday = 1;
    tm.tm_hour = 12;
    mktime(&tm);
    char head[64];
    if (!time_locale() || !strftime_l(head, sizeof head, "%B %Y", &tm, time_locale()))
      strftime(head, sizeof head, "%B %Y", &tm);
    fl_font(FL_HELVETICA_BOLD, 15);
    fl_color(p.fg);
    fl_draw(head, x(), y() + 4, w(), 28, FL_ALIGN_CENTER);
    fl_font(FL_HELVETICA, 13);
    fl_draw("‹", x() + 6, y() + 4, 24, 28, FL_ALIGN_CENTER);
    fl_draw("›", x() + w() - 30, y() + 4, 24, 28, FL_ALIGN_CENTER);
    int cw = (w() - 16) / 7, top = y() + 40;
    int start = first_weekday();
    fl_color(p.fg_dim);
    for (int i = 0; i < 7; i++) {
      int wd = (start + i) % 7;
      const char *name = time_locale() ? nl_langinfo_l(ABDAY_1 + wd, time_locale()) : nullptr;
      static const char *const c_days[] = {"Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"};
      fl_draw(name && *name ? name : c_days[wd], x() + 8 + i * cw, top, cw, 20, FL_ALIGN_CENTER);
    }
    int wday = (tm.tm_wday - start + 7) % 7; // the column of the 1st
    int mdays = 31;
    for (int d = 28; d <= 31; d++) {
      struct tm t2{};
      t2.tm_year = year - 1900;
      t2.tm_mon = month;
      t2.tm_mday = d;
      t2.tm_hour = 12;
      mktime(&t2);
      if (t2.tm_mon != month) { mdays = d - 1; break; }
    }
    time_t now = time(nullptr);
    struct tm today;
    localtime_r(&now, &today);
    for (int d = 1; d <= mdays; d++) {
      int idx = wday + d - 1;
      int cx = x() + 8 + (idx % 7) * cw, cy = top + 24 + (idx / 7) * 26;
      bool is_today = today.tm_year + 1900 == year && today.tm_mon == month && today.tm_mday == d;
      if (is_today) {
        fl_color(p.accent);
        fl_pie(cx + cw / 2 - 12, cy, 24, 24, 0, 360);
        fl_color(p.accent_fg);
      } else fl_color(p.fg);
      char b[8];
      snprintf(b, sizeof b, "%d", d);
      fl_draw(b, cx, cy, cw, 24, FL_ALIGN_CENTER);
    }
  }
  int handle(int e) override {
    if (e == FL_PUSH) {
      if (Fl::event_y() < y() + 34) {
        if (Fl::event_x() < x() + 40) step(-1);
        else if (Fl::event_x() > x() + w() - 40) step(1);
      }
      return 1;
    }
    if (e == FL_MOUSEWHEEL) {
      step(Fl::event_dy() > 0 ? 1 : -1);
      return 1;
    }
    return Fl_Widget::handle(e);
  }
};


void update_clock() {
  time_t now = time(nullptr);
  struct tm tm;
  localtime_r(&now, &tm);
  char buf[64];
  strftime(buf, sizeof buf, P.clock_fmt.c_str(), &tm);
  if (!P.clock->label() || strcmp(P.clock->label(), buf)) {
    P.clock->copy_label(buf);
    char tip[128];
    strftime(tip, sizeof tip, "%A, %d %B %Y", &tm);
    P.clock->copy_tooltip(tip);
    relayout();
  }
}

static bool read_battery(int &pct, std::string &status) {
  if (P.bat_path.empty()) return false;
  std::string cap, st;
  if (!fld::read_file(P.bat_path + "/capacity", cap)) return false;
  fld::read_file(P.bat_path + "/status", st);
  pct = atoi(cap.c_str());
  status = fld::trim(st);
  return true;
}

void update_battery() {
  int pct;
  std::string status;
  if (!read_battery(pct, status)) {
    P.battery->hide();
    return;
  }
  P.battery->show();
  bool charging = status == "Charging" || status == "Full";
  const char *level = pct > 80 ? "full" : pct > 40 ? "good" : pct > 15 ? "low" : "caution";
  std::string icon = std::string("battery-") + level + (charging ? "-charging" : "");
  panel_icon(P.battery, icon, "battery");
  char buf[16];
  snprintf(buf, sizeof buf, "%d%%", pct);
  P.battery->copy_label(buf);
  P.battery->copy_tooltip((status + ", " + buf).c_str());
}

void clock_cb(Fl_Widget *w, void *) {
  if (panel_popup_toggle(w)) return; // open: a second click closes it
  PanelPopup pop(260, 220);
  new Calendar(1, 1, 258, 218);
  pop.end();
  pop.popup_at(w, P.top);
}

void clock_menu(fld::Menu &m) {
  auto copy = [](const char *fmt) {
    char buf[128];
    time_t t = time(nullptr);
    strftime(buf, sizeof buf, fmt, localtime(&t));
    Fl::copy(buf, (int)strlen(buf), 1);
  };
  m.item(_("Copy Date"), [copy] { copy("%Y-%m-%d"); });
  m.item(_("Copy Time"), [copy] { copy("%H:%M:%S"); });
  m.item(_("Copy Date and Time"), [copy] { copy("%c"); }).divider();
  m.item(_("Date && Time Settings…"), [] { fld::spawn({"fl-settings", "datetime"}); });
  m.item(_("Clock Format…"), [] { fld::spawn({"fl-settings", "panel"}); });
}
