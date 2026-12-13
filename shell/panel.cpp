// fl-panel: the fldesktop taskbar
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


// ---------------------------------------------------------------------------
// Task list model (foreign toplevels)

struct Task;
class TaskButton;

struct Task {
  zwlr_foreign_toplevel_handle_v1 *handle = nullptr;
  std::string title, app_id;
  bool activated = false, minimized = false, maximized = false, fullscreen = false;
  bool p_activated = false, p_minimized = false, p_maximized = false, p_fullscreen = false;
  TaskButton *button = nullptr;
  uint64_t order = 0;
};

static std::vector<std::unique_ptr<Task>> g_tasks;
static uint64_t g_task_counter = 0;
static wl_seat *g_seat = nullptr;
static zwlr_foreign_toplevel_manager_v1 *g_ftl_mgr = nullptr;
static void relayout_tasks();
static void update_task_button(Task *t);

static void ftl_title(void *data, zwlr_foreign_toplevel_handle_v1 *, const char *title) {
  static_cast<Task *>(data)->title = title ? title : "";
}
static void ftl_app_id(void *data, zwlr_foreign_toplevel_handle_v1 *, const char *app_id) {
  static_cast<Task *>(data)->app_id = app_id ? app_id : "";
}
static void ftl_output_enter(void *, zwlr_foreign_toplevel_handle_v1 *, wl_output *) {}
static void ftl_output_leave(void *, zwlr_foreign_toplevel_handle_v1 *, wl_output *) {}
static void ftl_state(void *data, zwlr_foreign_toplevel_handle_v1 *, wl_array *state) {
  Task *t = static_cast<Task *>(data);
  t->p_activated = t->p_minimized = t->p_maximized = t->p_fullscreen = false;
  uint32_t *s;
  for (s = (uint32_t *)state->data; (char *)s < (char *)state->data + state->size; s++) {
    switch (*s) {
      case ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED: t->p_activated = true; break;
      case ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED: t->p_minimized = true; break;
      case ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MAXIMIZED: t->p_maximized = true; break;
      case ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_FULLSCREEN: t->p_fullscreen = true; break;
    }
  }
}
static void ftl_done(void *data, zwlr_foreign_toplevel_handle_v1 *) {
  Task *t = static_cast<Task *>(data);
  t->activated = t->p_activated;
  t->minimized = t->p_minimized;
  t->maximized = t->p_maximized;
  t->fullscreen = t->p_fullscreen;
  if (t->activated) {
    for (auto &o : g_tasks) if (o.get() != t && o->activated) { o->activated = false; update_task_button(o.get()); }
  }
  if (!t->button) relayout_tasks();
  else update_task_button(t);
}
static void ftl_closed(void *data, zwlr_foreign_toplevel_handle_v1 *h) {
  Task *t = static_cast<Task *>(data);
  zwlr_foreign_toplevel_handle_v1_destroy(h);
  for (auto it = g_tasks.begin(); it != g_tasks.end(); ++it) {
    if (it->get() == t) {
      g_tasks.erase(it);
      break;
    }
  }
  relayout_tasks();
}
static void ftl_parent(void *, zwlr_foreign_toplevel_handle_v1 *, zwlr_foreign_toplevel_handle_v1 *) {}

static const zwlr_foreign_toplevel_handle_v1_listener kHandleListener = {
    ftl_title, ftl_app_id, ftl_output_enter, ftl_output_leave, ftl_state, ftl_done, ftl_closed, ftl_parent,
};

static void mgr_toplevel(void *, zwlr_foreign_toplevel_manager_v1 *, zwlr_foreign_toplevel_handle_v1 *h) {
  auto t = std::make_unique<Task>();
  t->handle = h;
  t->order = ++g_task_counter;
  zwlr_foreign_toplevel_handle_v1_add_listener(h, &kHandleListener, t.get());
  g_tasks.push_back(std::move(t));
}
static void mgr_finished(void *, zwlr_foreign_toplevel_manager_v1 *) { g_ftl_mgr = nullptr; }
static const zwlr_foreign_toplevel_manager_v1_listener kMgrListener = {mgr_toplevel, mgr_finished};

static void reg_global(void *, wl_registry *reg, uint32_t name, const char *iface, uint32_t version) {
#ifdef FLD_HAVE_PAGER
  if (pager_bind(reg, name, iface, version)) return;
#endif
  if (!strcmp(iface, zwlr_foreign_toplevel_manager_v1_interface.name)) {
    g_ftl_mgr = (zwlr_foreign_toplevel_manager_v1 *)wl_registry_bind(
        reg, name, &zwlr_foreign_toplevel_manager_v1_interface, std::min<uint32_t>(version, 3));
    zwlr_foreign_toplevel_manager_v1_add_listener(g_ftl_mgr, &kMgrListener, nullptr);
  } else if (!strcmp(iface, wl_seat_interface.name) && !g_seat) {
    g_seat = (wl_seat *)wl_registry_bind(reg, name, &wl_seat_interface, 1);
  }
}
static void reg_global_remove(void *, wl_registry *, uint32_t) {}
static const wl_registry_listener kRegListener = {reg_global, reg_global_remove};

// ---------------------------------------------------------------------------
// Widgets

Fl_Color panel_bg() { return fld::palette().panel_bg; }
Fl_Color panel_fg() { return fld::palette().panel_fg; }
// whether the panel is light (Appearance > Panel, or the light theme)
bool panel_is_light() {
  uchar r, g, b;
  Fl::get_color(panel_bg(), r, g, b);
  return 0.2126 * r + 0.7152 * g + 0.0722 * b > 128;
}
// a step away from the panel colour: darker on a light panel, lighter on a dark one
Fl_Color panel_shade(float amount) {
  return fl_color_average(panel_bg(), panel_is_light() ? FL_BLACK : FL_WHITE, 1.0f - amount);
}
Fl_Color panel_hover() { return panel_shade(panel_is_light() ? 0.08f : 0.15f); }

static Fl_Image *icon_for_app_id(const std::string &app_id, int size) {
  static std::map<std::string, std::string> cache;
  auto it = cache.find(app_id);
  std::string icon;
  if (it != cache.end()) icon = it->second;
  else {
    fld::DesktopEntry e;
    if (fld::find_application(app_id, e) || fld::find_application(fld::lower(app_id), e)) icon = e.icon;
    else {
      // reverse-DNS app ids: try the last component (org.gnome.Foo -> foo)
      size_t d = app_id.rfind('.');
      if (d != std::string::npos && fld::find_application(app_id.substr(d + 1), e)) icon = e.icon;
    }
    if (icon.empty()) icon = app_id;
    cache[app_id] = icon;
  }
  return fld::icon_first({icon, fld::lower(icon), "application-x-executable"}, size);
}

class TaskButton : public Fl_Widget {
public:
  Task *task;
  bool hover = false;
  bool press_active = false; // the window was the active one when pressed
  TaskButton(Task *t, int x, int y, int w, int h) : Fl_Widget(x, y, w, h), task(t) {}
  void draw() override {
    // the active window shows only by its accent underline; a box on hover
    fl_color(panel_bg());
    fl_rectf(x(), y(), w(), h());
    if (hover) {
      fl_color(panel_hover());
      fl_rounded_rectf(x() + 1, y() + 3, w() - 2, h() - 6, 5);
    }
    if (task->activated) {
      fl_color(fld::palette().accent);
      fl_rounded_rectf(x() + 8, y() + h() - 6, w() - 16, 3, 1);
    }
    int ix = x() + 8;
    if (Fl_Image *img = icon_for_app_id(task->app_id, 20)) {
      img->draw(ix, y() + (h() - 20) / 2);
      ix += 26;
    }
    fl_font(FL_HELVETICA, 13);
    fl_color(task->minimized ? fl_color_average(panel_fg(), panel_bg(), 0.55f) : panel_fg());
    std::string t = task->title.empty() ? task->app_id : task->title;
    // ellipsize
    int avail = x() + w() - 8 - ix;
    if (fl_width(t.c_str()) > avail) {
      while (!t.empty() && fl_width((t + "…").c_str()) > avail) {
        t.pop_back();
        while (!t.empty() && (t.back() & 0xC0) == 0x80) t.pop_back();
      }
      t += "…";
    }
    fl_draw(fld::escape_at(t).c_str(), ix, y(), avail, h(), FL_ALIGN_LEFT | FL_ALIGN_CLIP);
  }
  int handle(int e) override;
};

static void task_menu(Task *t) {
  Fl_Menu_Item items[] = {
      {t->maximized ? "Restore" : "Maximize", 0, nullptr, (void *)1},
      {t->minimized ? "Show" : "Minimize", 0, nullptr, (void *)2, FL_MENU_DIVIDER},
      {"Close", 0, nullptr, (void *)3},
      {nullptr}};
  const Fl_Menu_Item *m = items->popup(Fl::event_x(), Fl::event_y());
  if (!m) return;
  switch ((long)m->user_data()) {
    case 1:
      if (t->maximized) zwlr_foreign_toplevel_handle_v1_unset_maximized(t->handle);
      else zwlr_foreign_toplevel_handle_v1_set_maximized(t->handle);
      break;
    case 2:
      if (t->minimized) {
        zwlr_foreign_toplevel_handle_v1_unset_minimized(t->handle);
        if (g_seat) zwlr_foreign_toplevel_handle_v1_activate(t->handle, g_seat);
      } else zwlr_foreign_toplevel_handle_v1_set_minimized(t->handle);
      break;
    case 3: zwlr_foreign_toplevel_handle_v1_close(t->handle); break;
  }
}

int TaskButton::handle(int e) {
  switch (e) {
    case FL_ENTER: hover = true; redraw(); return 1;
    case FL_LEAVE: hover = false; redraw(); return 1;
    case FL_PUSH:
      if (Fl::event_button() == FL_RIGHT_MOUSE) {
        task_menu(task);
        return 1;
      }
      if (Fl::event_button() == FL_MIDDLE_MOUSE) {
        zwlr_foreign_toplevel_handle_v1_close(task->handle);
        return 1;
      }
      // as it was before the press: the press itself may move the focus
      press_active = task->activated && !task->minimized;
      return 1;
    case FL_RELEASE:
      if (Fl::event_button() != FL_LEFT_MOUSE || !Fl::event_inside(this)) return 1;
      if (press_active && !task->minimized) {
        zwlr_foreign_toplevel_handle_v1_set_minimized(task->handle);
      } else {
        if (task->minimized) zwlr_foreign_toplevel_handle_v1_unset_minimized(task->handle);
        if (g_seat) zwlr_foreign_toplevel_handle_v1_activate(task->handle, g_seat);
      }
      return 1;
  }
  return Fl_Widget::handle(e);
}

// Calendar popup ---------------------------------------------------------------

// The user's time locale (LC_TIME, else LANG), for the calendar only: the
// programs' own LC_TIME stays "C" for their formats.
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

// ---------------------------------------------------------------------------
// Panel window

struct Panel {
  Fl_Double_Window *win = nullptr;
  fld::FlatButton *menu_btn = nullptr;
  Fl_Group *quick = nullptr;
  Fl_Widget *pager = nullptr;
  Fl_Group *tasks = nullptr;
  fld::FlatButton *volume = nullptr;
  fld::FlatButton *keyboard = nullptr;
  fld::FlatButton *network = nullptr;
  fld::FlatButton *bluetooth = nullptr;
  fld::FlatButton *printer = nullptr;
  fld::FlatButton *nightlight = nullptr;
  fld::FlatButton *qsettings = nullptr; // quick settings ([Panel] QuickSettings)
  fld::FlatButton *weather = nullptr;
  fld::FlatButton *sysmon = nullptr;
  fld::FlatButton *privacy = nullptr;
  fld::FlatButton *clipboard = nullptr;
  fld::FlatButton *battery = nullptr;
  fld::FlatButton *bell = nullptr;
  fld::FlatButton *clock = nullptr;
  fld::FlatButton *power = nullptr;
  std::vector<applets::Loaded> plugins; // applet plugins (fld_applet.h)
  bool top = false;
  std::string clock_fmt = "%a %d %b  %H:%M";
  int volume_pct = -1;
  bool muted = false;
  std::string bat_path;
  std::vector<std::string> quick_apps;
};

static Panel P;


static void update_task_button(Task *t) {
  if (t->button) t->button->redraw();
}

static void relayout_tasks() {
  if (!P.tasks) return;
  // drop buttons of tasks that are gone
  for (int i = P.tasks->children() - 1; i >= 0; i--) {
    TaskButton *b = (TaskButton *)P.tasks->child(i);
    bool alive = false;
    for (auto &t : g_tasks) if (t.get() == b->task) alive = true;
    if (!alive) {
      P.tasks->remove(b);
      Fl::delete_widget(b);
    }
  }
  std::vector<Task *> list;
  for (auto &t : g_tasks) list.push_back(t.get());
  std::sort(list.begin(), list.end(), [](Task *a, Task *b) { return a->order < b->order; });
  int n = (int)list.size();
  if (n) {
    int bw = std::min(220, P.tasks->w() / n);
    int x = P.tasks->x();
    for (Task *t : list) {
      if (!t->button) {
        t->button = new TaskButton(t, x, P.tasks->y(), bw, P.tasks->h());
        P.tasks->add(t->button);
      }
      t->button->resize(x, P.tasks->y(), bw - 2, P.tasks->h());
      t->button->copy_tooltip(t->title.c_str());
      x += bw;
    }
  }
  // the task area has no box: redraw the window so a removed button's pixels go
  if (P.win) P.win->redraw();
  else P.tasks->redraw();
}


static void update_clock() {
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

static void update_battery() {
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

// Volume via wpctl (PipeWire) or pactl (PulseAudio) ---------------------------

static bool have_wpctl() { static int v = -1; if (v < 0) v = !fld::which("wpctl").empty(); return v; }
static bool have_pactl() { static int v = -1; if (v < 0) v = !fld::which("pactl").empty(); return v; }

#ifdef FLD_HAVE_MPRIS
#include "mpris.h"
#endif
#ifdef FLD_HAVE_AUDIO
#include "audiobackend.h"
static AudioBackend *g_audio = nullptr;

static void update_volume_widget();

// What the panel itself just set. PipeWire reports a change a little later,
// and the reports in between (the route of a sound card and its node are
// separate objects) still carry the old level or mute: for a moment the
// panel keeps its own values, so the next key press steps from the level it
// set and Mute toggles what is really there.
static struct {
  int pct = -1, muted = -1;
  double until = 0;
} g_vol_pending;
static double mono_now() {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9;
}
static void vol_pending(int pct, int muted) {
  if (pct >= 0) g_vol_pending.pct = pct;
  if (muted >= 0) g_vol_pending.muted = muted;
  g_vol_pending.until = mono_now() + 0.6;
}

static void audio_changed() {
  const Audio::Device *d = g_audio->defaultDevice(Audio::Sink);
  bool was_visible = P.volume->visible();
  if (d && g_audio->isConnected()) {
    int pct = (int)lround(Audio::level(d->volumes) * 100);
    bool muted = d->muted;
    if (mono_now() < g_vol_pending.until) {
      // a report that agrees ends the wait; an older one is ignored
      if (g_vol_pending.pct >= 0) {
        if (pct == g_vol_pending.pct) g_vol_pending.pct = -1;
        else pct = g_vol_pending.pct;
      }
      if (g_vol_pending.muted >= 0) {
        if ((int)muted == g_vol_pending.muted) g_vol_pending.muted = -1;
        else muted = g_vol_pending.muted;
      }
    } else {
      g_vol_pending.pct = g_vol_pending.muted = -1;
    }
    P.volume_pct = pct;
    P.muted = muted;
  } else {
    P.volume_pct = -1;
  }
  update_volume_widget();
  if (was_visible != (bool)P.volume->visible()) relayout();
  // the programs recording from a microphone (not from a monitor of the output)
  std::vector<std::string> rec;
  for (const Audio::Stream *s : g_audio->streams(Audio::Recording)) {
    if (s->corked) continue;
    const Audio::Device *dev = g_audio->device(s->deviceId);
    if (dev && dev->isMonitor) continue;
    std::string n = !s->appName.empty() ? s->appName : s->binary;
    if (!n.empty() && std::find(rec.begin(), rec.end(), n) == rec.end()) rec.push_back(n);
  }
  privacy_audio(rec);
  privacy_video(g_audio->model().videoUsers, g_audio->model().videoRunning);
}
#endif

static const char *volume_icon(int pct, bool muted) {
  return muted || pct == 0 ? "audio-volume-muted"
         : pct < 34        ? "audio-volume-low"
         : pct < 67        ? "audio-volume-medium"
                           : "audio-volume-high";
}

static void query_volume() {
#ifdef FLD_HAVE_AUDIO
  if (g_audio) return; // updates arrive from the PipeWire backend
#endif
  std::string out;
  P.volume_pct = -1;
  if (have_wpctl() && fld::run_capture({"wpctl", "get-volume", "@DEFAULT_AUDIO_SINK@"}, out) == 0) {
    // "Volume: 0.45 [MUTED]"
    double v = 0;
    if (sscanf(out.c_str(), "Volume: %lf", &v) == 1) P.volume_pct = (int)lround(v * 100);
    P.muted = out.find("MUTED") != std::string::npos;
  } else if (have_pactl() && fld::run_capture({"pactl", "get-sink-volume", "@DEFAULT_SINK@"}, out) == 0) {
    size_t p = out.find('%');
    if (p != std::string::npos) {
      size_t s = out.rfind(' ', p);
      P.volume_pct = atoi(out.substr(s + 1, p - s - 1).c_str());
    }
    std::string m;
    fld::run_capture({"pactl", "get-sink-mute", "@DEFAULT_SINK@"}, m);
    P.muted = m.find("yes") != std::string::npos;
  }
}

static void update_volume_widget() {
  if (P.volume_pct < 0) {
    P.volume->hide();
    return;
  }
  P.volume->show();
  panel_icon(P.volume, volume_icon(P.volume_pct, P.muted), "audio-speakers");
  char tip[64];
  snprintf(tip, sizeof tip, "Volume %d%%%s", P.volume_pct, P.muted ? " (muted)" : "");
  P.volume->copy_tooltip(tip);
  P.volume->redraw();
}

static void set_volume(int pct) {
  pct = std::max(0, std::min(150, pct));
#ifdef FLD_HAVE_AUDIO
  if (g_audio) {
    if (const Audio::Device *d = g_audio->defaultDevice(Audio::Sink)) {
      g_audio->setDeviceLevel(d->id, pct / 100.0f);
      vol_pending(pct, -1);
    }
    P.volume_pct = pct;
    update_volume_widget();
    return;
  }
#endif
  char v[16];
  std::string out;
  if (have_wpctl()) {
    snprintf(v, sizeof v, "%d%%", pct);
    fld::run_capture({"wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", v}, out);
  } else if (have_pactl()) {
    snprintf(v, sizeof v, "%d%%", pct);
    fld::run_capture({"pactl", "set-sink-volume", "@DEFAULT_SINK@", v}, out);
  }
  P.volume_pct = pct;
  update_volume_widget();
}

static void toggle_mute() {
#ifdef FLD_HAVE_AUDIO
  if (g_audio) {
    // set what the panel shows the opposite of, not what the last report said
    if (const Audio::Device *d = g_audio->defaultDevice(Audio::Sink)) {
      bool muted = !P.muted;
      g_audio->setDeviceMute(d->id, muted);
      vol_pending(-1, muted);
      P.muted = muted;
      update_volume_widget();
    }
    return;
  }
#endif
  std::string out;
  if (have_wpctl()) fld::run_capture({"wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "toggle"}, out);
  else if (have_pactl()) fld::run_capture({"pactl", "set-sink-mute", "@DEFAULT_SINK@", "toggle"}, out);
  P.muted = !P.muted;
  update_volume_widget();
}

static std::string sink_name() {
#ifdef FLD_HAVE_AUDIO
  if (g_audio)
    if (const Audio::Device *d = g_audio->defaultDevice(Audio::Sink)) return d->description;
#endif
  return "";
}

int panel_volume_pct() {
  if (P.volume_pct < 0) query_volume();
  return P.volume_pct;
}

bool panel_volume_muted() { return P.muted; }

void panel_volume_set(int pct) {
  if (P.muted) toggle_mute();
  set_volume(std::clamp(pct, 0, 150));
}

void panel_volume_step(int delta) {
  if (P.volume_pct < 0) query_volume();
  if (P.volume_pct < 0) return;
  // the keys stop at 100 %; above that only the mixer goes
  int pct = P.volume_pct;
  if (delta > 0) pct = pct >= 100 ? pct : std::min(100, pct + delta);
  else pct = std::max(0, pct + delta);
  if (P.muted && delta > 0) toggle_mute(); // turning it up unmutes
  set_volume(pct);
  osd_show(volume_icon(pct, false), pct, sink_name());
}

void panel_volume_toggle_mute() {
  bool muted = !P.muted;
  toggle_mute();
  // muted: the level that comes back on unmute, with "Muted" over it
  if (P.volume_pct >= 0) osd_show(volume_icon(P.volume_pct, muted), P.volume_pct, muted ? "Muted" : sink_name());
}

void panel_mic_toggle_mute() {
  bool muted = false;
#ifdef FLD_HAVE_AUDIO
  if (g_audio) {
    const Audio::Device *d = g_audio->defaultDevice(Audio::Source);
    if (!d) return;
    muted = !d->muted;
    g_audio->toggleDefaultMute(Audio::Source);
  } else
#endif
  {
    std::string out;
    if (have_wpctl()) {
      fld::run_capture({"wpctl", "set-mute", "@DEFAULT_AUDIO_SOURCE@", "toggle"}, out);
      fld::run_capture({"wpctl", "get-volume", "@DEFAULT_AUDIO_SOURCE@"}, out);
      muted = out.find("MUTED") != std::string::npos;
    } else if (have_pactl()) {
      fld::run_capture({"pactl", "set-source-mute", "@DEFAULT_SOURCE@", "toggle"}, out);
      fld::run_capture({"pactl", "get-source-mute", "@DEFAULT_SOURCE@"}, out);
      muted = out.find("yes") != std::string::npos;
    } else {
      return;
    }
  }
  osd_show(muted ? "microphone-sensitivity-muted" : "microphone-sensitivity-high", -1,
           muted ? "Microphone off" : "Microphone on");
}

class VolumeButton : public fld::FlatButton {
public:
  using fld::FlatButton::FlatButton;
  int handle(int e) override {
    if (e == FL_MOUSEWHEEL) {
      set_volume(P.volume_pct - Fl::event_dy() * 5);
      return 1;
    }
    if (e == FL_PUSH && Fl::event_button() == FL_MIDDLE_MOUSE) {
      toggle_mute();
      return 1;
    }
    return fld::FlatButton::handle(e);
  }
};

static void volume_menu(fld::Menu &m) {
  m.toggle("Mute", P.muted, [] { toggle_mute(); }).divider();
  m.item(_("Sound Settings…"), [] { fld::spawn({"fl-settings", "sound"}); });
  m.item(_("Volume Mixer…"), [] { fld::spawn({"fl-mixer"}); });
}

static void volume_cb(Fl_Widget *w, void *) {
  if (panel_popup_toggle(w)) return; // open: a second click closes it
  // measured, so that larger fonts fit: the slider takes what Mute leaves
  const char *mute_l = _("Mute"), *settings_l = _("Sound Settings"), *mixer_l = _("Volume Mixer");
  const char *hint_l = _("On the icon: scroll to adjust, middle-click to mute");
  int row = std::max(26, fld::ui_font_size() + 12);
  fl_font(FL_HELVETICA, fld::ui_size(12));
  int bw = std::max(116, (int)std::max(fl_width(settings_l), fl_width(mixer_l)) + 20);
  int PW = std::max(260, 12 + 2 * bw + 4 + 12);
  fl_font(FL_HELVETICA, FL_NORMAL_SIZE);
  int mute_w = (int)fl_width(mute_l) + FL_NORMAL_SIZE + 14; // the box, a gap, the text
  fl_font(FL_HELVETICA, fld::ui_size(11));
  int hint_w = PW - 24, hint_h = 0;
  fl_measure(hint_l, hint_w, hint_h, 0);
  int media_h = 0;
#ifdef FLD_HAVE_MPRIS
  static mpris::Player player;
  const mpris::Player *ap = mpris::active(mpris::Client::get().state());
  if (ap) {
    player = *ap;
    media_h = 62;
  }
#endif
  int oy = media_h;
  int body_h = 12 + row + 4 + hint_h + 6 + row + 8;
  PanelPopup pop(PW, body_h + media_h);
#ifdef FLD_HAVE_MPRIS
  if (media_h) {
    // now playing: what, and the buttons (they act on the active player)
    static std::string what, who;
    what = fld::escape_at(player.title.empty() ? player.identity : player.title);
    who = fld::escape_at(player.title.empty() ? "" : (player.artist.empty() ? player.identity : player.artist));
    Fl_Box *t = new Fl_Box(12, 8, 140, 22, what.c_str());
    t->labelfont(FL_HELVETICA_BOLD);
    t->labelsize(13);
    t->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP);
    t->tooltip(what.c_str());
    Fl_Box *a = new Fl_Box(12, 30, 140, 20, who.c_str());
    a->labelsize(12);
    a->labelcolor(fld::palette().fg_dim);
    a->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP);
    struct Btn {
      const char *icon, *tip, *method;
      bool on;
    } btns[] = {{"media-skip-backward", "Previous", "Previous", player.can_prev},
                {player.status == "Playing" ? "media-playback-pause" : "media-playback-start",
                 player.status == "Playing" ? "Pause" : "Play", "PlayPause", player.can_play || player.can_pause},
                {"media-skip-forward", "Next", "Next", player.can_next}};
    int bx = 156;
    for (auto &b : btns) {
      fld::FlatButton *fb = new fld::FlatButton(bx, 12, 30, 30);
      fb->icon_name(b.icon, 18);
      if (!fld::icon(b.icon, 18)) fb->copy_label(!strcmp(b.method, "Next") ? "⏭" : !strcmp(b.method, "Previous") ? "⏮" : "⏯");
      fb->tooltip(b.tip);
      fb->callback([](Fl_Widget *, void *m) { mpris::Client::get().command((const char *)m); }, (void *)b.method);
      if (!b.on) fb->deactivate();
      bx += 32;
    }
    Fl_Box *line = new Fl_Box(12, media_h - 6, PW - 24, 1);
    line->box(FL_FLAT_BOX);
    line->color(fld::palette().border);
  }
#endif
  int mute_x = PW - 12 - mute_w;
  Fl_Slider *s = new Fl_Slider(12, oy + 12 + (row - 22) / 2, mute_x - 8 - 12, 22);
  s->type(FL_HOR_NICE_SLIDER);
  s->bounds(0, 100);
  s->step(1);
  s->value(std::min(100, P.volume_pct));
  s->callback([](Fl_Widget *sl, void *) { set_volume((int)((Fl_Slider *)sl)->value()); });
  s->when(FL_WHEN_CHANGED);
  Fl_Check_Button *m = new fld::CheckButton(mute_x, oy + 12, mute_w, row, mute_l);
  m->value(P.muted);
  m->callback([](Fl_Widget *, void *) { toggle_mute(); });
  int hy = oy + 12 + row + 4;
  Fl_Box *more = new Fl_Box(12, hy, hint_w, hint_h);
  more->labelsize(fld::ui_size(11));
  more->labelcolor(fld::palette().fg_dim);
  more->label(hint_l);
  more->align(FL_ALIGN_LEFT | FL_ALIGN_TOP | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
  int by = hy + hint_h + 6;
  Fl_Button *settings = new Fl_Button(12, by, bw, row, settings_l);
  settings->labelsize(fld::ui_size(12));
  settings->callback([](Fl_Widget *b, void *) {
    fld::spawn({"fl-settings", "sound"});
    b->window()->hide();
  });
  Fl_Button *mixer = new Fl_Button(PW - 12 - bw, by, bw, row, mixer_l);
  mixer->labelsize(fld::ui_size(12));
  mixer->callback([](Fl_Widget *b, void *) {
    fld::spawn({"fl-mixer"});
    b->window()->hide();
  });
  pop.end();
  pop.popup_at(w, P.top);
}

static void clock_cb(Fl_Widget *w, void *) {
  if (panel_popup_toggle(w)) return; // open: a second click closes it
  PanelPopup pop(260, 220);
  new Calendar(1, 1, 258, 218);
  pop.end();
  pop.popup_at(w, P.top);
}

static void launcher_cb(Fl_Widget *, void *) { fld::toggle_launcher(); }

// QuickLaunch in panel.ini; the panel restarts when it changes
static std::vector<std::string> quick_ids() {
  fld::Ini c;
  c.load(fld::fld_config_dir() + "/panel.ini");
  std::vector<std::string> r;
  for (auto &x : fld::split(c.get("Panel", "QuickLaunch", "fl-files;fl-term;fl-edit"), ';')) {
    std::string t = fld::trim(x);
    if (fld::ends_with(t, ".desktop")) t.resize(t.size() - 8);
    if (!t.empty()) r.push_back(t);
  }
  return r;
}

static void set_quick_ids(const std::vector<std::string> &ids) {
  fld::Ini c;
  std::string path = fld::fld_config_dir() + "/panel.ini";
  c.load(path);
  c.set("Panel", "QuickLaunch", fld::join(ids, ";"));
  c.save(path);
}

static void quick_menu(fld::DesktopEntry *e, fld::Menu &m) {
  std::string id = e->id;
  if (fld::ends_with(id, ".desktop")) id.resize(id.size() - 8);
  auto ids = quick_ids();
  int i = (int)(std::find(ids.begin(), ids.end(), id) - ids.begin());
  int n = (int)ids.size();
  m.item(_("Open"), [e] { e->launch(); });
  for (auto &a : e->actions) {
    std::string aid = a.id;
    m.item(fld::Menu::text(a.name), [e, aid] { e->launch_action(aid); });
  }
  m.divider();
  m.item(_("Move Left"), [i] {
    auto l = quick_ids();
    if (i > 0 && i < (int)l.size()) std::swap(l[(size_t)i], l[(size_t)i - 1]);
    set_quick_ids(l);
  }, i > 0 && i < n ? 0 : FL_MENU_INACTIVE);
  m.item(_("Move Right"), [i] {
    auto l = quick_ids();
    if (i + 1 < (int)l.size()) std::swap(l[(size_t)i], l[(size_t)i + 1]);
    set_quick_ids(l);
  }, i + 1 < n ? 0 : FL_MENU_INACTIVE);
  m.item(_("Remove from Quick Launch"), [id] {
    auto l = quick_ids();
    l.erase(std::remove(l.begin(), l.end(), id), l.end());
    set_quick_ids(l);
  });
  m.divider();
  panel_menu_items(m);
}

static void clock_menu(fld::Menu &m) {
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

static void volume_menu(fld::Menu &m);

static void quick_cb(Fl_Widget *w, void *) {
  fld::DesktopEntry *e = (fld::DesktopEntry *)w->user_data();
  e->launch();
}

// The power popup: a card like the other panel popups, one row per action
static void power_cb(Fl_Widget *btn, void *) {
  if (panel_popup_toggle(btn)) return; // open: a second click closes it
  using fld::PowerAction;
  static const PowerAction actions[] = {PowerAction::Lock, PowerAction::LogOut, PowerAction::Suspend,
                                        PowerAction::Reboot, PowerAction::PowerOff};
  const fld::Palette &pal = fld::palette();
  const int W = 230, RH = 38, PAD = 8;
  int H = PAD + 5 * RH + 9 + RH + PAD;
  PanelPopup pop(W, H);
  static int chosen;
  chosen = -1;
  int y = PAD;
  auto row = [&](const char *icon, const char *label, int id, bool active) {
    fld::FlatButton *b = new fld::FlatButton(PAD, y, W - 2 * PAD, RH);
    b->copy_label(label);
    b->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    b->color(pal.bg2);
    b->labelcolor(pal.fg);
    if (Fl_Image *img = fld::ui_icon(icon, 20)) b->icon_image(img);
    // hovered rows in the accent, like the Apps menu's selected row
    b->hover_color(pal.accent);
    b->hover_ink(pal.accent_fg, fld::ui_icon(icon, 20, pal.accent_fg));
    b->callback([](Fl_Widget *w, void *d) {
      chosen = (int)(long)d;
      w->window()->hide();
    }, (void *)(long)id);
    if (!active) b->deactivate();
    y += RH;
    return b;
  };
  for (int i = 0; i < 5; i++) {
    row(fld::power_icon(actions[i]), fld::power_label(actions[i]), i, fld::can_power(actions[i]));
    if (actions[i] == PowerAction::LogOut || i == 4) {
      Fl_Box *line = new Fl_Box(PAD + 4, y + 4, W - 2 * PAD - 8, 1);
      line->box(FL_FLAT_BOX);
      line->color(pal.border);
      y += 9;
    }
  }
  H = y + RH + PAD;
  row("preferences-system", _("Power Settings…"), 100, true);
  pop.size(W, H);
  pop.end();
  pop.popup_at(btn, P.top);
  if (chosen == 100) fld::spawn({"fl-settings", "power"});
  else if (chosen >= 0) fld::confirm_power(actions[chosen]);
}

// True if a real keyboard is connected (a key device with auto repeat and the
// kbd handler in /proc/bus/input/devices); virtual keyboards are not counted.
static bool have_physical_keyboard() {
  std::string data;
  if (!fld::read_file("/proc/bus/input/devices", data)) return true;
  bool kbd = false, virt = false;
  unsigned long ev = 0;
  for (auto &line : fld::split(data + "\n\n", '\n', true)) {
    if (line.empty()) {
      if (kbd && (ev & 0x100000) && !virt) return true;
      kbd = virt = false;
      ev = 0;
    } else if (fld::starts_with(line, "H: Handlers=")) {
      kbd = (" " + line.substr(12) + " ").find(" kbd ") != std::string::npos;
    } else if (fld::starts_with(line, "B: EV=")) {
      ev = strtoul(line.c_str() + 6, nullptr, 16);
    } else if (fld::starts_with(line, "S: Sysfs=")) {
      virt = line.find("/virtual/") != std::string::npos;
    }
  }
  return false;
}

#ifdef FLD_HAVE_NM
#include "network_ui.h"
#include "nmclient.h"

static std::string g_net_tip;

static void network_changed() {
  const nm::State &st = nm::Client::get().state();
  if (!st.running) {
    if (P.network->visible()) { P.network->hide(); relayout(); }
    return;
  }
  const char *icon;
  if (st.primary_type == "802-11-wireless") icon = nm::signal_icon(st.primary_strength);
  else if (!st.primary_type.empty()) icon = "network-wired";
  else if (!st.networking) icon = "network-offline";
  else icon = "network-wired-disconnected";
  bool connecting = false;
  for (auto &d : st.devices) if (d.connecting) connecting = true;
  if (connecting && st.primary_type.empty()) icon = "network-wired-acquiring";
  panel_icon(P.network, icon, "fl-network");
  g_net_tip = st.primary_id.empty() ? (st.networking ? "Not connected" : "Networking is off")
                                    : "Connected to " + st.primary_id;
  for (auto &d : st.devices)
    // the loopback device is no network connection
    if (d.connected && !d.ip4.empty() && d.iface != "lo" && d.ip4[0].compare(0, 4, "127.") != 0) {
      g_net_tip += "\n" + d.iface + ": " + d.ip4[0];
      break;
    }
  for (auto &c : st.connections)
    if (c.active && (c.type == "vpn" || c.type == "wireguard")) g_net_tip += "\nVPN: " + c.id;
  P.network->tooltip(g_net_tip.c_str());
  network_popup_refresh();
  if (!P.network->visible()) { P.network->show(); relayout(); }
  P.network->redraw();
}

#endif

// ---- applet plugins -------------------------------------------------------

static const char *plugin_config(const char *id, const char *key, const char *def) {
  static std::string v;
  fld::Ini c;
  c.load(fld::fld_config_dir() + "/panel.ini");
  v = c.get(std::string("Applet:") + id, key, def ? def : "");
  return v.c_str();
}

static void plugin_spawn(const char *const *argv) {
  std::vector<std::string> a;
  for (; argv && *argv; argv++) a.push_back(*argv);
  if (!a.empty()) fld::spawn(a);
}

static void load_plugins(const fld::Ini &cfg) {
  static fld_applet_host host;
  host.abi_version = FLD_APPLET_ABI_VERSION;
  host.height = PANEL_H - 4;
  host.bg = panel_bg();
  host.fg = panel_fg();
  host.hover = panel_hover();
  host.relayout = relayout;
  host.config = plugin_config;
  host.spawn = plugin_spawn;
  std::vector<std::string> disabled;
  for (auto &s : fld::split(cfg.get("Panel", "DisabledApplets", ""), ','))
    if (!fld::trim(s).empty()) disabled.push_back(fld::trim(s));
  P.plugins = applets::load(applets::search_dirs(FLD_LIBDIR), disabled, host);
}

void relayout() {
  if (!P.win) return;
  int W = P.win->w(), H = P.win->h();
  int x = 4;
  P.menu_btn->resize(x, 2, P.menu_btn->w(), H - 4);
  x += P.menu_btn->w() + 4;
  P.quick->resize(x, 2, P.quick->children() * 36, H - 4);
  int qx = x;
  for (int i = 0; i < P.quick->children(); i++) P.quick->child(i)->resize(qx + i * 36, 2, 34, H - 4);
  x += P.quick->w() + 8;
  if (P.pager && P.pager->visible()) {
    P.pager->resize(x, 2, P.pager->w(), H - 4);
    x += P.pager->w() + 8;
  }
  // right side, right to left
  int r = W - 4;
  P.power->resize(r - 34, 2, 34, H - 4);
  r -= 36;
  if (P.bell && P.bell->visible()) {
    P.bell->resize(r - 34, 2, 34, H - 4);
    r -= 36;
  }
  if (P.qsettings && P.qsettings->visible()) {
    P.qsettings->resize(r - 34, 2, 34, H - 4);
    r -= 36;
  }
  r -= 2;
  fl_font(FL_HELVETICA, 14);
  int cw = (int)fl_width(P.clock->label() ? P.clock->label() : "00:00") + 24;
  P.clock->resize(r - cw, 2, cw, H - 4);
  r -= cw + 2;
  if (P.battery->visible()) {
    int bw = (int)fl_width(P.battery->label() ? P.battery->label() : "100%") + 40;
    P.battery->resize(r - bw, 2, bw, H - 4);
    r -= bw + 2;
  }
  if (P.weather && P.weather->visible()) {
    fl_font(FL_HELVETICA, 14);
    int ww = (int)fl_width(P.weather->label() ? P.weather->label() : "00°") + 40;
    P.weather->resize(r - ww, 2, ww, H - 4);
    r -= ww + 2;
  }
  if (P.sysmon && P.sysmon->visible()) {
    P.sysmon->resize(r - 60, 2, 60, H - 4);
    r -= 62;
  }
  if (P.privacy && P.privacy->visible()) {
    int pw = P.privacy->w();
    P.privacy->resize(r - pw, 2, pw, H - 4);
    r -= pw + 2;
  }
  // applet plugins keep their own width
  for (auto it = P.plugins.rbegin(); it != P.plugins.rend(); ++it) {
    Fl_Widget *w = (Fl_Widget *)it->widget;
    if (!w->visible()) continue;
    w->resize(r - w->w(), 2, w->w(), H - 4);
    r -= w->w() + 2;
  }
  for (fld::FlatButton *b : {P.nightlight, P.clipboard, P.printer, P.bluetooth}) {
    if (b && b->visible()) {
      b->resize(r - 34, 2, 34, H - 4);
      r -= 36;
    }
  }
  if (P.network && P.network->visible()) {
    P.network->resize(r - 34, 2, 34, H - 4);
    r -= 36;
  }
  if (P.keyboard && P.keyboard->visible()) {
    P.keyboard->resize(r - 34, 2, 34, H - 4);
    r -= 36;
  }
  if (P.volume->visible()) {
    P.volume->resize(r - 34, 2, 34, H - 4);
    r -= 36;
  }
  P.tasks->resize(x, 2, std::max(10, r - x - 8), H - 4);
  relayout_tasks();
  // hidden applets stay outside the panel: a hidden one left at 0,0 that
  // redraws itself on a timer (battery, weather, ...) marks the menu button's
  // place as damaged without drawing it, and on Wayland a stale buffer shows
  // through there ("Apps" cut to "ɔs")
  for (int i = 0; i < P.win->children(); i++) {
    Fl_Widget *c = P.win->child(i);
    if (!c->visible()) c->position(-c->w() - 100, 2);
  }
  P.win->redraw();
}

// ---- right-click menus ----------------------------------------------------------------------

static std::map<Fl_Widget *, std::function<void(fld::Menu &)>> &context_menus() {
  static std::map<Fl_Widget *, std::function<void(fld::Menu &)>> m;
  return m;
}

void panel_context_menu(Fl_Widget *w, std::function<void(fld::Menu &)> fill) { context_menus()[w] = std::move(fill); }

void panel_menu_items(fld::Menu &m) {
  m.item(_("Panel Settings…"), [] { fld::spawn({"fl-settings", "panel"}); });
}

// the panel's own menu (a right click on an empty part)
static void panel_menu() {
  fld::Menu m;
  m.item(_("Task Manager…"), [] { fld::spawn({"fl-taskmgr"}); });
  m.item(_("Applications…"), [] { fld::toggle_launcher(); }).divider();
  m.item(_("Lock Screen"), [] { fld::lock_screen(); }, fld::can_lock() ? 0 : FL_MENU_INACTIVE).divider();
  nightlight_menu_items(m);
#ifdef FLD_HAVE_NOTIFY
  dnd_menu_items(m);
#endif
  weather_menu_items(m);
  if (!P.sysmon || !P.sysmon->visible())
    m.item(_("Show a System Monitor"), [] {
      fld::Ini c;
      c.load(fld::fld_config_dir() + "/panel.ini");
      c.set_bool("Panel", "SystemMonitor", true);
      c.save(fld::fld_config_dir() + "/panel.ini");
    });
  m.divider();
  panel_menu_items(m);
  m.item(_("Settings…"), [] { fld::spawn({"fl-settings"}); });
  m.popup();
}

// the innermost visible widget under x, y
static Fl_Widget *panel_widget_at(Fl_Group *g, int x, int y) {
  for (int i = g->children() - 1; i >= 0; i--) {
    Fl_Widget *c = g->child(i);
    if (!c->visible() || x < c->x() || y < c->y() || x >= c->x() + c->w() || y >= c->y() + c->h()) continue;
    if (Fl_Group *cg = c->as_group()) {
      Fl_Widget *in = panel_widget_at(cg, x, y);
      return in ? in : c;
    }
    return c;
  }
  return nullptr;
}

class PanelWindow : public Fl_Double_Window {
public:
  using Fl_Double_Window::Fl_Double_Window;
  int handle(int e) override {
    if (e == FL_PUSH && Fl::event_button() == FL_RIGHT_MOUSE) {
      Fl_Widget *w = panel_widget_at(this, Fl::event_x(), Fl::event_y());
      auto it = w ? context_menus().find(w) : context_menus().end();
      if (it != context_menus().end()) {
        fld::Menu m;
        it->second(m);
        m.popup();
        return 1;
      }
      // task buttons have their own menu
      if (!w || w == P.tasks || w == P.quick) {
        panel_menu();
        return 1;
      }
    }
    return Fl_Double_Window::handle(e);
  }
  void resize(int X, int Y, int W, int H) override {
    Fl_Double_Window::resize(X, Y, W, H);
    relayout();
  }
  void draw() override {
    // the panel colour, not the scheme's window background (plastic tiles
    // one in, which showed between the buttons as a lighter strip)
    fl_color(panel_bg());
    fl_rectf(0, 0, w(), h());
    draw_children();
    // thin separator line towards the screen
    fl_color(panel_is_light() ? fld::palette().border : panel_shade(0.2f));
    if (P.top) fl_xyline(0, h() - 1, w());
    else fl_xyline(0, 0, w());
  }
};

// Timers wake the panel only as often as needed (it runs on battery-powered
// laptops): the clock when its text can change, the volume only without the
// PipeWire backend (which reports changes), the battery every 30 s.
static double now_s() {
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static void clock_tick(void *) {
  update_clock();
  // recomputed from the wall clock each time, so a resume from suspend or a
  // changed time zone is right at the next firing; 50 ms after the change
  // so that the new minute has surely begun
  Fl::add_timeout(fld::strftime_next_change(P.clock_fmt, now_s()) + 0.05, clock_tick);
}

static bool volume_polled() {
#ifdef FLD_HAVE_AUDIO
  return !g_audio;
#else
  return true;
#endif
}

static void volume_tick(void *) {
  if (!volume_polled()) return;
  query_volume();
  update_volume_widget();
  Fl::repeat_timeout(3.0, volume_tick);
}

static void battery_tick(void *) {
#ifdef FLD_HAVE_POWER
  if (!power_indicator_active()) update_battery();
#else
  update_battery();
#endif
  Fl::repeat_timeout(30.0, battery_tick);
}

void panel_icon(fld::FlatButton *b, const std::string &name, const char *fallback) {
  Fl_Image *img = fld::symbolic_icon(name, 18, panel_fg());
  if (!img && fallback) img = fld::symbolic_icon(fallback, 18, panel_fg());
  b->icon_image(img);
}

fld::FlatButton *make_btn(int w, const char *icon, const char *tip, Fl_Callback *cb) {
  auto *b = new fld::FlatButton(0, 0, w, PANEL_H - 4);
  b->color(panel_bg());
  b->labelcolor(panel_fg());
  b->labelsize(14);
  b->hover_color(panel_hover());
  if (icon) b->icon_name(icon, 20);
  if (tip) b->copy_tooltip(tip);
  b->callback(cb);
  return b;
}

// Everything that the panel reads at start; when it changes the panel restarts.
static std::string settings_signature() {
  fld::Ini p, d, w;
  p.load(fld::fld_config_dir() + "/panel.ini");
  d.load(fld::desktop_config_path());
  w.load(fld::fld_config_dir() + "/wm.ini");
  std::string sig = p.to_string() + "|" + w.get("behaviour", "panel_position", "bottom");
  for (const char *k : {"Theme", "Accent", "Font", "FontSize", "Scheme", "IconsFollowAccent", "PanelTheme"})
    sig += "|" + d.get("Appearance", k);
  return sig + "|" + d.get("General", "IconTheme");
}

int main(int argc, char **argv) {
  // fl-panel --action <name> [arg]: the keys (fl-wm), before any window
  if (argc >= 3 && !strcmp(argv[1], "--action")) {
    std::string a = argv[2];
    for (int i = 3; i < argc; i++) a += std::string(" ") + argv[i];
    return panel_action_main(a);
  }
  fld::init_app("fldesktop.panel", argc, argv);
  // The shell window is borderless and fl-wm knows it by its title; any other
  // window (dialogs, fl_choice) gets an ordinary app id, or fl-wm would give
  // it the shell role too.
  Fl_Window::default_xclass("fl-panel");
  static int s_argc = argc;
  static char **s_argv = argv;
  static std::string s_sig = settings_signature();
  auto check_restart = [] {
    if (settings_signature() != s_sig) fld::restart_self(s_argc, s_argv);
  };
  static fld::ConfigWatcher w1(fld::fld_config_dir() + "/panel.ini", check_restart);
  static fld::ConfigWatcher w2(fld::desktop_config_path(), check_restart);
  static fld::ConfigWatcher w3(fld::fld_config_dir() + "/wm.ini", check_restart);
  fld::Ini cfg;
  cfg.load(fld::fld_config_dir() + "/panel.ini");
  std::string wm_pos;
  {
    fld::Ini wm;
    wm.load(fld::fld_config_dir() + "/wm.ini");
    wm_pos = fld::lower(wm.get("behaviour", "panel_position", "bottom"));
  }
  P.top = wm_pos == "top";
  P.clock_fmt = cfg.get("Clock", "Format", P.clock_fmt);
  std::string quick = cfg.get("Panel", "QuickLaunch", "fl-files;fl-term;fl-edit");
  for (auto &d : fld::list_dir("/sys/class/power_supply")) {
    std::string type;
    fld::read_file("/sys/class/power_supply/" + d + "/type", type);
    if (fld::trim(type) == "Battery") { P.bat_path = "/sys/class/power_supply/" + d; break; }
  }

  P.win = new PanelWindow(1024, PANEL_H, "fldesktop.panel");
  // Escape must not close the panel (FLTK's default for a window): after a
  // popup closes the panel keeps the keyboard, and a second Escape quit it
  P.win->callback([](Fl_Widget *w, void *) {
    if ((Fl::event() == FL_SHORTCUT || Fl::event() == FL_KEYBOARD) && Fl::event_key() == FL_Escape) return;
    w->hide();
  });
  P.win->color(panel_bg());
  P.win->box(FL_FLAT_BOX);
  P.win->border(0);

  P.menu_btn = make_btn(96, "start-here", "Applications (Super+Space)", launcher_cb);
  P.menu_btn->copy_label(_("Apps"));
  if (!fld::icon("start-here", 20)) P.menu_btn->icon_name("view-app-grid-symbolic", 20);
  if (!fld::icon("start-here", 20) && !fld::icon("view-app-grid-symbolic", 20))
    P.menu_btn->icon_name("applications-other", 20);

  panel_context_menu(P.menu_btn, [](fld::Menu &m) {
    m.item(_("Open Applications"), [] { fld::toggle_launcher(); }).divider();
    m.item(_("Task Manager…"), [] { fld::spawn({"fl-taskmgr"}); });
    m.item(_("Settings…"), [] { fld::spawn({"fl-settings"}); }).divider();
    panel_menu_items(m);
  });

  P.quick = new Fl_Group(0, 0, 10, PANEL_H);
  static std::vector<std::unique_ptr<fld::DesktopEntry>> quick_entries;
  for (auto &id : fld::split(quick, ';')) {
    auto e = std::make_unique<fld::DesktopEntry>();
    if (!fld::find_application(fld::trim(id), *e)) continue;
    auto *b = make_btn(34, nullptr, e->name.c_str(), quick_cb);
    b->icon_name(e->icon.c_str(), 22);
    b->user_data(e.get());
    fld::DesktopEntry *ep = e.get();
    panel_context_menu(b, [ep](fld::Menu &m) { quick_menu(ep, m); });
    quick_entries.push_back(std::move(e));
  }
  P.quick->end();
#ifdef FLD_HAVE_PAGER
  // the workspace pager: Pager=auto (when fl-wm has several workspaces) | never
  if (fld::lower(cfg.get("Panel", "Pager", "auto")) != "never") P.pager = pager_create();
#endif

  P.tasks = new Fl_Group(0, 0, 10, PANEL_H);
  P.tasks->end();
  P.tasks->box(FL_NO_BOX);

  P.volume = new VolumeButton(0, 0, 34, PANEL_H - 4);
  P.volume->color(panel_bg());
  P.volume->hover_color(panel_hover());
  P.volume->callback(volume_cb);
  panel_context_menu(P.volume, volume_menu);
  P.volume->hide();
  // on-screen keyboard button: KeyboardButton=auto (no physical keyboard) | always | never
  std::string kb_mode = fld::lower(cfg.get("Panel", "KeyboardButton", "auto"));
  if (kb_mode == "always" || (kb_mode == "auto" && !have_physical_keyboard())) {
    P.keyboard = make_btn(34, "input-keyboard", "On-screen keyboard",
                          [](Fl_Widget *, void *) { fld::spawn({"fl-osk"}); });
    if (!fld::icon("input-keyboard", 20)) P.keyboard->copy_label("⌨");
    panel_context_menu(P.keyboard, [](fld::Menu &m) {
      m.item(_("Show On-screen Keyboard"), [] { fld::spawn({"fl-osk"}); });
      m.item(_("Keyboard Settings…"), [] { fld::spawn({"fl-settings", "keyboard"}); }).divider();
      panel_menu_items(m);
    });
  }
#ifdef FLD_HAVE_NM
  P.network = make_btn(34, "network-wired", "Network", [](Fl_Widget *w, void *) { network_popup(w); });
  panel_context_menu(P.network, network_context_menu);
  P.network->hide();
#endif
#ifdef FLD_HAVE_BLUETOOTH
  Fl::lock();
  P.bluetooth = bluetooth_indicator_create();
#endif
#ifdef FLD_HAVE_PRINTERS
  P.printer = printer_indicator_create();
#endif
  P.nightlight = nightlight_indicator_create();
  P.weather = weather_create();
  P.sysmon = sysmon_create(cfg.get_bool("Panel", "SystemMonitor", false));
  P.privacy = privacy_create(cfg.get_bool("Panel", "PrivacyIndicator", true));
  P.clipboard = clipboard_indicator_create();
  P.battery = make_btn(70, "battery-good", "Battery", nullptr);
  P.battery->hide();
#ifdef FLD_HAVE_POWER
  Fl::lock();
  power_indicator_start(P.battery);
#endif
#ifdef FLD_HAVE_UDISKS
  Fl::lock();
  drives_start();
#endif
  P.clock = make_btn(140, nullptr, nullptr, clock_cb);
  panel_context_menu(P.clock, clock_menu);
#ifdef FLD_HAVE_NOTIFY
  Fl::lock();
  P.bell = notify_indicator_create();
#endif
  load_plugins(cfg);
  P.qsettings = quick_settings_create();
  if (!cfg.get_bool("Panel", "QuickSettings", true)) P.qsettings->hide();
  P.power = make_btn(34, "system-shutdown", "Power", power_cb);
  if (Fl_Image *pi = fld::symbolic_icon("system-shutdown", 18, panel_fg())) P.power->icon_image(pi);
  panel_context_menu(P.power, [](fld::Menu &m) {
    using fld::PowerAction;
    for (PowerAction a : {PowerAction::Lock, PowerAction::LogOut, PowerAction::Suspend, PowerAction::Reboot,
                          PowerAction::PowerOff}) {
      m.item(fld::power_label(a), [a] { fld::confirm_power(a); },
             fld::can_power(a) ? 0 : FL_MENU_INACTIVE);
      if (a == PowerAction::LogOut) m.divider();
    }
    m.divider();
    m.item(_("Power Settings…"), [] { fld::spawn({"fl-settings", "power"}); });
  });
  P.win->end();
  P.win->resizable(P.tasks);
  P.win->size_range(200, PANEL_H, 0, PANEL_H);

  update_clock();
#ifdef FLD_HAVE_AUDIO
  Fl::lock();
  g_audio = AudioBackend::create();
  if (g_audio) {
    g_audio->on_changed = audio_changed;
    g_audio->on_connection = [](bool) { audio_changed(); };
  }
#endif
#ifdef FLD_HAVE_NM
  Fl::lock();
  nm::Client::get().on_changed = network_changed;
  // the panel also answers NetworkManager's requests for Wi-Fi passwords
  nm::Client::get().start_secret_agent([](const std::string &ssid, std::function<void(const std::string &)> reply) {
    reply(nm::ask_wifi_password(ssid, true));
  });
#endif
  query_volume();
  update_volume_widget();
  update_battery();
  relayout();
  Fl::lock();
  panel_actions_listen(cfg.get_bool("Panel", "OSD", true));

  // A layer surface along the screen edge that reserves its height; the
  // compositor gives it the output's width. Without layer-shell it is an
  // ordinary borderless window fl-wm knows by its title, and follows the
  // screen size itself (FLTK ignores configure sizes for those).
  P.win->size(Fl::w(), PANEL_H);
  fld::LayerConfig layer;
  layer.layer = fld::LayerConfig::Top;
  layer.anchor = fld::LayerConfig::AnchorLeft | fld::LayerConfig::AnchorRight |
                 (P.top ? fld::LayerConfig::AnchorTop : fld::LayerConfig::AnchorBottom);
  layer.exclusive_zone = PANEL_H;
  layer.keyboard = fld::LayerConfig::KeyboardOnDemand;
  layer.ns = "fldesktop.panel";
  if (!fld::show_as_layer(P.win, layer)) { // not show(argc, argv): it resets the theme colors
    Fl::add_handler([](int e) -> int {
      if (e == FL_SCREEN_CONFIGURATION_CHANGED) P.win->size(Fl::w(), PANEL_H);
      return 0;
    });
    P.win->show();
  }
  wl_display *dpy = fl_wl_display();
  if (dpy) {
    wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &kRegListener, nullptr);
    wl_display_roundtrip(dpy);
    if (!g_ftl_mgr) fprintf(stderr, "fl-panel: compositor lacks wlr-foreign-toplevel-management\n");
  } else {
    fprintf(stderr, "fl-panel: needs a Wayland session\n");
  }
  clock_tick(nullptr);
  if (volume_polled()) Fl::add_timeout(3.0, volume_tick);
  Fl::add_timeout(1.0, battery_tick);
  return Fl::run();
}
