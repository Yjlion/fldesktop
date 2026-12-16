// fl-panel: the task list (wlr foreign toplevels) and its buttons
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
zwlr_foreign_toplevel_manager_v1 *g_ftl_mgr = nullptr;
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
extern const wl_registry_listener kRegListener;
const wl_registry_listener kRegListener = {reg_global, reg_global_remove};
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
      {t->maximized ? _("Restore") : _("Maximize"), 0, nullptr, (void *)1},
      {t->minimized ? _("Show") : _("Minimize"), 0, nullptr, (void *)2, FL_MENU_DIVIDER},
      {_("Close"), 0, nullptr, (void *)3},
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


static void update_task_button(Task *t) {
  if (t->button) t->button->redraw();
}

void relayout_tasks() {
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
