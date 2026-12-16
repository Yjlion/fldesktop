// fl-term: what main.cpp, term_panes_ui.cpp, term_prefs.cpp and term_menus.cpp
// share (the program, not the libraries)
//   main.cpp           color schemes, windows and tabs, global shortcuts, main
//   term_panes_ui.cpp  split panes and the search bar
//   term_prefs.cpp     profiles, settings and the preferences dialog
//   term_menus.cpp     the menus, the tab menu, moving tabs between windows
#pragma once
#include "fld/window_move.h"
#include "fld/json.h" // first: X11 headers define Bool
#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Hold_Browser.H>
#include <FL/Fl_Hor_Value_Slider.H>
#include <FL/Fl_Input.H>
#include <FL/fl_draw.H>
#include <FL/Fl_Menu_Bar.H>
#include <FL/Fl_Menu_Item.H>
#include <FL/Fl_Return_Button.H>
#include <FL/Fl_Spinner.H>
#include <FL/fl_ask.H>
#include <FL/platform.H>
#if defined(FLTK_USE_WAYLAND)
#include <wayland-client.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "fld/ini.h"
#include "fld/theme.h"
#include "fld/util.h"
#include "fld/widgets.h"
#include "ssh_ui.h"
#include "fld/menus.h"
#include "fld/tab_bar.h"
#include "fld/tab_move.h"
#include "term_panes.h"
#include "term_settings.h"
#include "term_widget.h"

struct TabSpec {
  std::vector<std::string> cmd;
  std::string cwd, title, scheme, profile;
  bool hold = false, hold_on_error = false;
};

struct Tab {
  TermWidget *term;   // the pane with the focus
  bool own_scheme; // keeps its colour scheme (SSH profiles, --scheme)
  TabSpec spec;       // how it was started (Duplicate Tab)
  std::string custom; // a name given with Rename Tab (wins over the title)
  std::vector<TermWidget *> panes{}; // all of the tab's terminals
  bool broadcast = false;            // what is typed in one pane goes to all
  term::PaneTree tree{0};            // how they share the tab
};
const int PANE_GAP = 4;

struct App {
  Fl_Double_Window *win = nullptr;
  Fl_Menu_Bar *menubar = nullptr;
  fld::TabBar *tabbar = nullptr;
  Fl_Group *area = nullptr; // holds the terminals; only the current one is visible
  std::vector<Tab> tabs;
  int current = 0;
  std::string fixed_title;
  term::Settings set;
  bool hold = false, hold_on_error = false;
  std::vector<term::Profile> profiles;
  // the search bar (Ctrl+Shift+F)
  Fl_Group *search = nullptr;
  Fl_Input *search_in = nullptr;
  Fl_Check_Button *search_case = nullptr;
  Fl_Box *search_msg = nullptr;
};
extern App g;

// defined in one unit, used in another
void update_opaque_region();
TermWidget *cur();
int index_of(TermWidget *t);
term::Rect area_rect();
void layout_tab(Tab &tb);
void load_profiles();
const TermColors *scheme_colors(const std::string &name);
void update_title();
void relayout();
void select_tab(int i);
void close_tab(int i);
void reorder_tab(int from, int to);
void move_tab(int delta);
void setup_term(TermWidget *t, const TabSpec &spec);
void apply_profile(TabSpec &s, const std::string &name);
TermWidget *add_tab(const TabSpec &spec);
void new_tab(const std::string &profile = "");
void split_pane(bool side_by_side);
void close_pane(TermWidget *t);
void focus_pane(term::Dir d);
void search_bar(bool on);
void make_search_bar(int W, int H);
void profiles_dialog();
void new_window();
void open_ssh_tab(const std::vector<std::string> &cmd, const std::string &title, const std::string &scheme, bool hold, bool hold_on_error);
void toggle_menubar();
void set_tabs_mode(term::TabsMode m);
void preferences_dialog();
void show_menu(TermWidget *t, void *);
void tab_to_window(int i);
std::string export_tab(int i);
bool spec_from_state(const std::string &state, TabSpec &spec, std::string &custom);
bool import_tab(const std::string &state, int at);
void tab_moved_away(int i);
void tab_menu(int i);
int global_shortcuts(int e);
// term_menus.cpp: the menu bar, which builds its menus again when opened
Fl_Menu_Bar *make_menubar(int X, int Y, int W, int H);
// term_panes_ui.cpp: the group the panes of a tab go in (draws the gaps)
Fl_Group *make_pane_area(int X, int Y, int W, int H);
