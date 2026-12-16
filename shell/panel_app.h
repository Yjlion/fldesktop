// fl-panel: what panel.cpp, panel_tasks.cpp, panel_volume.cpp and
// panel_clock.cpp share (not for the indicator files, which use panel.h)
#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Group.H>

#include "fld/widgets.h"
#include "applet_loader.h"
#include "panel.h"

namespace fld { class Menu; }
struct wl_registry_listener;
struct zwlr_foreign_toplevel_manager_v1;
class AudioBackend;

// The panel window and its widgets (panel.cpp)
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

extern Panel P;

// panel_tasks.cpp: the foreign toplevel manager, once the registry had it
extern zwlr_foreign_toplevel_manager_v1 *g_ftl_mgr;
extern const wl_registry_listener kRegListener;
#ifdef FLD_HAVE_AUDIO
// panel_volume.cpp: the PipeWire backend, or null (wpctl or pactl are polled)
extern AudioBackend *g_audio;
#endif

// panel_volume.cpp: the volume button (the wheel changes the volume)
fld::FlatButton *make_volume_button(int X, int Y, int W, int H);

// defined in one of panel.cpp, panel_tasks.cpp, panel_volume.cpp and
// panel_clock.cpp, used in another
void relayout_tasks();
void update_clock();
void update_battery();
void audio_changed();
void query_volume();
void update_volume_widget();
void volume_menu(fld::Menu &m);
void volume_cb(Fl_Widget *w, void *);
void clock_cb(Fl_Widget *w, void *);
void clock_menu(fld::Menu &m);
std::map<Fl_Widget *, std::function<void(fld::Menu &)>> &context_menus();
