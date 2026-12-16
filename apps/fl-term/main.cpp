#include "fld/i18n.h"
#include "fld/window_move.h"
#include "fld/json.h" // first: X11 headers define Bool
// fl-term: terminal emulator for fldesktop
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
#include "term_app.h"

static const char *kUsage =
    "Usage: fl-term [options] [-e command [args...]]\n"
    "  -e, --command CMD...    run CMD instead of the shell (rest of the arguments)\n"
    "  -d, --workdir DIR       start in DIR\n"
    "  -T, --title TITLE       window title\n"
    "  -g, --geometry COLSxROWS  initial size (default 90x26)\n"
    "      --hold              keep the window open after the command exits\n"
    "      --ssh PROFILE       connect to a saved SSH connection, an ~/.ssh/config host\n"
    "                          or user@host[:port]\n"
    "      --scheme NAME       color scheme: dark, light, red, green, blue\n"
    "      --profile NAME      start with a saved profile (Profiles in the menu)\n"
    "  -v, --version           show the version\n"
    "Tabs: Ctrl+Shift+T new tab, Ctrl+Shift+W close tab (or pane), Ctrl+PgUp/PgDn switch tabs.\n"
    "Panes: Ctrl+Shift+E side by side, Ctrl+Shift+O above and below, Ctrl+Shift+arrows move.\n"
    "Search: Ctrl+Shift+F.\n"
    "  -h, --help              show this help\n";

struct Scheme {
  const char *name;
  TermColors c;
};

// fg, bg, cursor, selection, then the 16 ANSI colors
static const Scheme kSchemes[] = {
    {"dark",
     {{0xdc, 0xdf, 0xe4}, {0x1e, 0x1f, 0x22}, {0xe6, 0xe6, 0xe6}, {0x3a, 0x4d, 0x6b},
      {{0x2e, 0x34, 0x36}, {0xe0, 0x4b, 0x4b}, {0x6a, 0xc1, 0x4b}, {0xe5, 0xc0, 0x4b},
       {0x4b, 0x8c, 0xe0}, {0xb0, 0x6b, 0xd8}, {0x3f, 0xbf, 0xbf}, {0xd3, 0xd7, 0xcf},
       {0x6e, 0x75, 0x7a}, {0xff, 0x6e, 0x6e}, {0x8a, 0xe2, 0x34}, {0xfc, 0xe9, 0x4f},
       {0x72, 0x9f, 0xcf}, {0xd4, 0x8f, 0xe6}, {0x63, 0xe0, 0xe0}, {0xff, 0xff, 0xff}}}},
    {"light",
     {{0x24, 0x26, 0x2b}, {0xfa, 0xfa, 0xfa}, {0x24, 0x26, 0x2b}, {0xb4, 0xd2, 0xf5},
      {{0x24, 0x26, 0x2b}, {0xc0, 0x1c, 0x28}, {0x26, 0xa2, 0x69}, {0xa2, 0x73, 0x04},
       {0x1c, 0x71, 0xd8}, {0x81, 0x3d, 0x9c}, {0x22, 0x89, 0x8a}, {0xb0, 0xb3, 0xb8},
       {0x5e, 0x5c, 0x64}, {0xe0, 0x1b, 0x24}, {0x2e, 0xc2, 0x7e}, {0xe5, 0xa5, 0x0a},
       {0x35, 0x84, 0xe4}, {0x91, 0x41, 0xac}, {0x33, 0xc7, 0xde}, {0x24, 0x26, 0x2b}}}},
};

// dark with a tinted background, for telling remote sessions apart
static TermColors tinted(uint8_t r, uint8_t g, uint8_t b) {
  TermColors c = kSchemes[0].c;
  c.bg[0] = r; c.bg[1] = g; c.bg[2] = b;
  c.palette[0][0] = r; c.palette[0][1] = g; c.palette[0][2] = b;
  return c;
}

static const TermColors *find_scheme(const std::string &name) {
  static TermColors red = tinted(0x33, 0x16, 0x18), green = tinted(0x14, 0x2b, 0x1c), blue = tinted(0x14, 0x22, 0x38);
  if (name == "red") return &red;
  if (name == "green") return &green;
  if (name == "blue") return &blue;
  for (auto &s : kSchemes)
    if (name == s.name) return &s.c;
  return nullptr;
}

// ---- windows, tabs and settings ------------------------------------------------
App g;

// FLTK declares its rectangular windows opaque to the compositor; a
// translucent background needs that undone (and redone at full opacity, which
// lets the compositor skip what is behind the window).
void update_opaque_region() {
#if defined(FLTK_USE_WAYLAND)
  if (!g.win || !g.win->shown() || !fl_wl_display()) return;
  struct wl_surface *surf = fl_wl_surface(fl_wl_xid(g.win));
  if (!surf) return;
  if (g.set.opacity < 0.999) {
    wl_surface_set_opaque_region(surf, nullptr);
  } else {
    struct wl_region *r = wl_compositor_create_region(fl_wl_compositor());
    wl_region_add(r, 0, 0, 1000000, 1000000);
    wl_surface_set_opaque_region(surf, r);
    wl_region_destroy(r);
  }
  g.win->redraw(); // the region applies with the next commit
#endif
}

TermWidget *cur() {
  if (g.tabs.empty()) return nullptr;
  return g.tabs[(size_t)std::max(0, std::min(g.current, (int)g.tabs.size() - 1))].term;
}

int index_of(TermWidget *t) {
  for (size_t i = 0; i < g.tabs.size(); i++)
    for (TermWidget *p : g.tabs[i].panes)
      if (p == t) return (int)i;
  return -1;
}

term::Rect area_rect() { return {g.area->x(), g.area->y(), g.area->w(), g.area->h()}; }

void layout_tab(Tab &tb) {
  for (auto &pr : tb.tree.layout(area_rect(), PANE_GAP)) {
    TermWidget *t = (TermWidget *)pr.first;
    t->resize(pr.second.x, pr.second.y, std::max(1, pr.second.w), std::max(1, pr.second.h));
  }
}

void load_profiles() {
  fld::Ini ini;
  ini.load(term::config_path());
  g.profiles = term::load_profiles(ini);
}

const TermColors *scheme_colors(const std::string &name) {
  const TermColors *c = find_scheme(name);
  return c ? c : &kSchemes[0].c;
}

void update_title() {
  TermWidget *t = cur();
  if (!g.fixed_title.empty()) {
    g.win->copy_label(g.fixed_title.c_str());
  } else {
    std::string tt = t ? (!g.tabs[(size_t)g.current].custom.empty() ? g.tabs[(size_t)g.current].custom : t->title()) : "";
    g.win->copy_label(tt.empty() ? _("Terminal") : tt.c_str());
  }
  if (g.tabbar) {
    std::vector<fld::TabInfo> tabs;
    for (auto &tb : g.tabs) {
      fld::TabInfo ti;
      ti.label = !tb.custom.empty() ? tb.custom : tb.term->title();
      std::string dir = tb.term->current_dir();
      ti.tooltip = dir.empty() ? ti.label : dir;
      tabs.push_back(ti);
    }
    g.tabbar->set_tabs(tabs, g.current);
  }
}

// Places the menu bar, tab bar and terminals for the current settings. The
// window keeps its size; the terminal area shrinks or grows.
void relayout() {
  int W = g.win->w(), H = g.win->h();
  int y = 0;
  if (g.set.show_menubar) {
    int mh = std::max(24, fld::ui_font_size() + 12);
    g.menubar->resize(0, 0, W, mh);
    g.menubar->show();
    y += mh;
  } else {
    g.menubar->hide();
  }
  if (term::tabs_visible(g.set.tabs, (int)g.tabs.size())) {
    int th = fld::TabBar::preferred_height();
    g.tabbar->resize(0, y, W, th);
    g.tabbar->show();
    y += th;
  } else {
    g.tabbar->hide();
  }
  int sh = g.search && g.search->visible() ? 34 : 0;
  g.area->resize(0, y, W, std::max(1, H - y - sh));
  if (sh) {
    g.search->resize(0, H - sh, W, sh);
    int bx = W - 8;
    // the right side: close, case, next, previous; the input takes the rest
    Fl_Widget *close = g.search->child(4), *cs = g.search->child(2), *nx = g.search->child(5), *pv = g.search->child(1);
    close->resize(bx - 28, H - sh + 4, 28, 26);
    bx -= 34;
    cs->resize(bx - 110, H - sh + 4, 110, 26);
    bx -= 116;
    nx->resize(bx - 34, H - sh + 4, 34, 26);
    pv->resize(bx - 70, H - sh + 4, 34, 26);
    bx -= 76;
    g.search_msg->resize(bx - 120, H - sh + 4, 120, 26);
    bx -= 124;
    g.search_in->resize(8, H - sh + 4, std::max(60, bx - 8), 26);
  }
  for (auto &tb : g.tabs) layout_tab(tb);
  // Only a minimum size: cell-sized resize steps made maximized and full
  // screen windows round down and leave a gap. Sent again only when it changes.
  if (TermWidget *t = cur()) {
    static int last_w = -1, last_h = -1;
    int mw = t->cell_w() * 10, mh = t->cell_h() * 3 + y;
    if (mw != last_w || mh != last_h) {
      g.win->size_range(mw, mh);
      last_w = mw;
      last_h = mh;
    }
  }
  g.win->redraw();
}

class MainWindow : public Fl_Double_Window {
public:
  using Fl_Double_Window::Fl_Double_Window;
  void resize(int x, int y, int w, int h) override {
    // Fl_Double_Window::resize also resizes the Wayland surface's buffer
    // (Fl_Widget::resize did not: a maximized window kept its old size in a
    // corner); relayout() then places the children.
    Fl_Double_Window::resize(x, y, w, h);
    if (g.area) relayout();
  }
  // On Wayland FLTK already draws into a back buffer that it copies as is to
  // the compositor; Fl_Double_Window's extra offscreen would be blended onto
  // it and lose the translucent background.
  void flush() override {
#if defined(FLTK_USE_WAYLAND)
    if (fl_wl_display()) {
      Fl_Window::flush();
      return;
    }
#endif
    Fl_Double_Window::flush();
  }
};

void select_tab(int i) {
  if (g.tabs.empty()) return;
  i = (i % (int)g.tabs.size() + (int)g.tabs.size()) % (int)g.tabs.size();
  g.current = i;
  for (size_t k = 0; k < g.tabs.size(); k++)
    for (TermWidget *p : g.tabs[k].panes) {
      if ((int)k == i) p->show();
      else p->hide();
    }
  update_title();
  cur()->take_focus();
  g.win->redraw();
}

void close_tab(int i) {
  if (i < 0 || i >= (int)g.tabs.size()) return;
  if (g.tabs.size() == 1) {
    g.win->hide();
    return;
  }
  std::vector<TermWidget *> panes = g.tabs[(size_t)i].panes;
  g.tabs.erase(g.tabs.begin() + i);
  for (TermWidget *t : panes) {
    g.area->remove(t);
    Fl::delete_widget(t); // the destructor ends the child process
  }
  if (g.current >= (int)g.tabs.size() || g.current > i) g.current = std::max(0, g.current - 1);
  if (g.current == i && i < (int)g.tabs.size()) g.current = i;
  relayout();
  select_tab(g.current);
}

// moves tab from to index to (dragged, or Move Tab Left/Right)
void reorder_tab(int from, int to) {
  int n = (int)g.tabs.size();
  if (from < 0 || from >= n || to < 0 || to >= n || from == to) return;
  fld::move_element(g.tabs, from, to);
  g.current = fld::moved_index(g.current, from, to);
  update_title();
}

void move_tab(int delta) { reorder_tab(g.current, g.current + delta); }

static void on_title(TermWidget *t, const char *, void *) {
  (void)t;
  update_title();
}


static void on_exit(TermWidget *t, int, void *) {
  // closing from inside the terminal's own callback: defer
  Fl::add_timeout(0, [](void *v) { close_pane((TermWidget *)v); }, t);
}

// a click (or Ctrl+Shift+arrow) in a pane makes it the tab's focused one
static void on_focus(TermWidget *t, void *) {
  int i = index_of(t);
  if (i < 0) return;
  if (g.tabs[(size_t)i].term != t) {
    g.tabs[(size_t)i].term = t;
    update_title();
    g.area->redraw();
  }
}


// font, colours and callbacks for a new terminal
void setup_term(TermWidget *t, const TabSpec &spec) {
  const term::Profile *pr = term::find_profile(g.profiles, spec.profile);
  int fs = pr && pr->font_size > 0 ? pr->font_size : g.set.font_size;
  if (fs > 0) t->set_font_size(fs);
  std::string scheme = !spec.scheme.empty() ? spec.scheme : pr && !pr->scheme.empty() ? pr->scheme : g.set.scheme;
  t->set_colors(*scheme_colors(scheme));
  t->set_opacity(pr && pr->opacity > 0 ? pr->opacity : g.set.opacity);
  t->set_scrollback_limit((size_t)g.set.scrollback);
  t->set_hold(spec.hold);
  t->set_hold_on_error(spec.hold_on_error);
  t->on_title = on_title;
  t->on_exit = on_exit;
  t->on_menu = show_menu;
  t->on_focus = on_focus;
  if (!spec.title.empty()) t->set_title(spec.title);
}

// a profile's command and folder go into a tab's spec
void apply_profile(TabSpec &s, const std::string &name) {
  const term::Profile *p = term::find_profile(g.profiles, name);
  if (!p) return;
  s.profile = name;
  if (s.cmd.empty() && !p->command.empty()) {
    bool shell = p->command.find_first_of("|&;<>()$`*?~\"'") != std::string::npos;
    s.cmd = shell ? std::vector<std::string>{"/bin/sh", "-c", p->command} : fld::shell_split(p->command);
  }
  if (!p->cwd.empty()) s.cwd = fld::expand_tilde(p->cwd);
}

TermWidget *add_tab(const TabSpec &spec) {
  g.area->begin();
  TermWidget *t = new TermWidget(g.area->x(), g.area->y(), g.area->w(), g.area->h());
  g.area->end();
  setup_term(t, spec);
  g.tabs.push_back({t, !spec.scheme.empty() || !spec.profile.empty(), spec, ""});
  g.tabs.back().panes = {t};
  g.tabs.back().tree.reset((intptr_t)t);
  g.current = (int)g.tabs.size() - 1;
  relayout();
  if (!t->start(spec.cmd, spec.cwd)) {
    fl_alert("%s", _("Could not start the terminal process."));
    close_tab(index_of(t));
    return nullptr;
  }
  select_tab(g.current);
  return t;
}

void new_tab(const std::string &profile) {
  TabSpec s;
  if (TermWidget *t = cur()) s.cwd = t->current_dir();
  apply_profile(s, profile.empty() ? g.set.default_profile : profile);
  add_tab(s);
}

int global_shortcuts(int e) {
  if (e != FL_SHORTCUT && e != FL_KEYBOARD) return 0;
  // only for the terminal window (not for dialogs)
  if (Fl::first_window() != g.win) return 0;
  int st = Fl::event_state();
  int key = Fl::event_key();
  bool ctrl = st & FL_CTRL, shift = st & FL_SHIFT, alt = st & FL_ALT;
  if (ctrl && shift && !alt) {
    switch (key) {
      case 'n': new_window(); return 1;
      case 't': new_tab(); return 1;
      case 'w':
        if (!g.tabs.empty() && g.tabs[(size_t)g.current].panes.size() > 1) close_pane(cur());
        else close_tab(g.current);
        return 1;
      case 'e': split_pane(true); return 1;
      case 'o': split_pane(false); return 1;
      case 'f': search_bar(true); return 1;
      case FL_Left: focus_pane(term::Dir::Left); return 1;
      case FL_Right: focus_pane(term::Dir::Right); return 1;
      case FL_Up: focus_pane(term::Dir::Up); return 1;
      case FL_Down: focus_pane(term::Dir::Down); return 1;
      case 'q': g.win->hide(); return 1;
      case 's': ssh_ui::connect_dialog(); return 1;
      case 'm': toggle_menubar(); return 1;
      case 'p': preferences_dialog(); return 1;
      case FL_Page_Up: move_tab(-1); return 1;
      case FL_Page_Down: move_tab(1); return 1;
    }
  }
  if (key == FL_Escape && !ctrl && !alt && g.search->visible() && Fl::focus() &&
      Fl::focus()->inside(g.search)) {
    search_bar(false);
    return 1;
  }
  if (ctrl && !shift && !alt) {
    if (key == FL_Page_Up) { select_tab(g.current - 1); return 1; }
    if (key == FL_Page_Down) { select_tab(g.current + 1); return 1; }
  }
  // Alt+1..9 picks a tab when there are several
  if (alt && !ctrl && !shift && key >= '1' && key <= '9' && g.tabs.size() > 1) {
    int i = key - '1';
    if (i < (int)g.tabs.size()) { select_tab(i); return 1; }
  }
  return 0;
}

static void close_cb(Fl_Widget *w, void *) { w->hide(); }

int main(int argc, char **argv) {
  fld::init_app("fl-term", argc, argv);
  std::vector<std::string> cmd;
  std::string workdir, title, ssh_arg, scheme_arg, adopted_name, profile_arg;
  int cols = 90, rows = 26;
  bool hold = false, hold_on_error = false;
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "-e" || a == "--command" || a == "-x") {
      for (int j = i + 1; j < argc; j++) cmd.push_back(argv[j]);
      // a single argument with spaces is a shell command line
      if (cmd.size() == 1 && cmd[0].find(' ') != std::string::npos) cmd = {"/bin/sh", "-c", cmd[0]};
      break;
    } else if ((a == "-d" || a == "--workdir" || a == "--working-directory") && i + 1 < argc) {
      workdir = argv[++i];
    } else if (fld::starts_with(a, "--working-directory=")) {
      workdir = a.substr(20);
    } else if ((a == "-T" || a == "--title") && i + 1 < argc) {
      title = argv[++i];
    } else if ((a == "-g" || a == "--geometry") && i + 1 < argc) {
      sscanf(argv[++i], "%dx%d", &cols, &rows);
    } else if (a == "--ssh" && i + 1 < argc) {
      ssh_arg = argv[++i];
    } else if (fld::starts_with(a, "--ssh=")) {
      ssh_arg = a.substr(6);
    } else if (a == "--scheme" && i + 1 < argc) {
      scheme_arg = argv[++i];
    } else if (a == "--profile" && i + 1 < argc) {
      profile_arg = argv[++i];
    } else if (a == "--adopt-tab" && i + 1 < argc) {
      // a tab dragged out of another window
      std::string state;
      TabSpec spec;
      if (fld::claim_tab_file(argv[++i], "fl-term", state) && spec_from_state(state, spec, adopted_name)) {
        cmd = spec.cmd;
        workdir = spec.cwd;
        title = spec.title;
        scheme_arg = spec.scheme;
        hold = spec.hold;
        hold_on_error = spec.hold_on_error;
      }
    } else if (a == "--hold-on-error") {
      hold_on_error = true;
    } else if (a == "--hold") {
      hold = true;
    } else if (a == "-h" || a == "--help") {
      fputs(kUsage, stdout);
      return 0;
    } else if (a == "-v" || a == "--version") {
      printf("fl-term %s\n", FLD_VERSION);
      return 0;
    } else {
      fprintf(stderr, "fl-term: unknown option %s\n%s", argv[i], kUsage);
      return 1;
    }
  }

  g.set = term::load_file();
  load_profiles();
  if (!profile_arg.empty() && !term::find_profile(g.profiles, profile_arg)) {
    fprintf(stderr, "fl-term: no profile \"%s\"\n", profile_arg.c_str());
    return 1;
  }
  std::string scheme_override;
  if (!ssh_arg.empty()) {
    ssh::Profile p = ssh_ui::resolve(ssh_arg);
    if (p.host.empty()) {
      fprintf(stderr, "fl-term: no host in \"%s\"\n", ssh_arg.c_str());
      return 1;
    }
    cmd = ssh::build_argv(p);
    if (title.empty()) title = p.target();
    if (!p.scheme.empty() && scheme_arg.empty()) scheme_arg = p.scheme;
    hold_on_error = true; // show why a connection failed
  }
  if (!scheme_arg.empty()) scheme_override = scheme_arg;

  g.win = new MainWindow(800, 500, title.empty() ? _("Terminal") : title.c_str());
  g.fixed_title = title;
  g.win->box(FL_NO_BOX); // the bars and terminals cover it; keeps the background translucent
  g.menubar = make_menubar(0, 0, 800, 26);
  g.menubar->box(FL_FLAT_BOX);
  g.tabbar = new fld::TabBar(0, 0, 800, fld::TabBar::preferred_height());
  g.tabbar->empty_label = _("Terminal");
  g.tabbar->on_select = [](int i) { select_tab(i); };
  // deferred: the tab bar is in its own event handler
  g.tabbar->on_close = [](int i) { Fl::add_timeout(0, [](void *v) { close_tab((int)(long)v); }, (void *)(long)i); };
  g.tabbar->on_new = [] { new_tab(); };
  g.tabbar->on_move = [](int from, int to) { reorder_tab(from, to); };
  g.tabbar->on_menu = [](int i) { tab_menu(i); };
  g.tabbar->on_detach = [](int i) { Fl::add_timeout(0, [](void *v) { tab_to_window((int)(long)v); }, (void *)(long)i); };
  g.tabbar->app_id = "fl-term";
  g.tabbar->on_export = [](int i) { return export_tab(i); };
  g.tabbar->on_import = [](const std::string &state, int at, bool) { return import_tab(state, at); };
  g.tabbar->on_moved_away = [](int i) {
    Fl::add_timeout(0, [](void *v) { tab_moved_away((int)(long)v); }, (void *)(long)i);
  };
  g.tabbar->on_tear_off = [](int i, const std::string &file) {
    // same as Move to New Window, with the tab's state
    if (i >= 0 && i < (int)g.tabs.size() && g.tabs[(size_t)i].term->has_children() &&
        fl_choice("%s", _("A program is still running in this tab. It ends when the tab moves to a new window."),
                  _("Cancel"), _("Move"), nullptr) != 1) {
      fld::discard_tab_file(file);
      return;
    }
    if (fld::spawn({fld::self_program("fl-term"), "--adopt-tab", file}))
      Fl::add_timeout(0, [](void *v) { close_tab((int)(long)v); }, (void *)(long)i);
    else fld::discard_tab_file(file);
  };
  g.area = make_pane_area(0, 0, 800, 500);
  g.area->box(FL_NO_BOX);
  g.area->end();
  make_search_bar(800, 500);
  g.win->resizable(g.area);
  g.win->callback(close_cb);
  g.win->end();
  ssh_ui::open_in_tab = open_ssh_tab;

  TabSpec first;
  first.cmd = cmd;
  first.cwd = workdir.empty() ? "" : fld::expand_tilde(workdir);
  first.scheme = scheme_override;
  first.hold = hold;
  first.hold_on_error = hold_on_error;
  // a profile for a plain start (no command, SSH or adopted tab)
  if (!profile_arg.empty()) apply_profile(first, profile_arg);
  else if (cmd.empty() && ssh_arg.empty() && adopted_name.empty() && !g.set.default_profile.empty())
    apply_profile(first, g.set.default_profile);
  g.area->begin();
  // the first terminal is created before the window is shown so the window
  // gets the size for cols x rows
  TermWidget *t = new TermWidget(0, 0, 800, 500);
  g.area->end();
  TabSpec look = first;
  look.title.clear();
  setup_term(t, look);
  g.tabs.push_back({t, !scheme_override.empty() || !first.profile.empty(), first, adopted_name});
  g.tabs.back().panes = {t};
  g.tabs.back().tree.reset((intptr_t)t);
  g.current = 0;

  int ww, wh;
  t->size_for(cols, rows, ww, wh);
  int extra = (g.set.show_menubar ? std::max(24, fld::ui_font_size() + 12) : 0) +
              (term::tabs_visible(g.set.tabs, 1) ? fld::TabBar::preferred_height() : 0);
  g.win->size(ww, wh + extra);
  relayout();
  update_title();
  fld::set_window_icon(g.win, "utilities-terminal");
  Fl::add_handler(global_shortcuts);

  g.win->show();
  update_opaque_region();
  if (!t->start(first.cmd, first.cwd)) {
    fl_alert("%s", _("Could not start the terminal process."));
    return 1;
  }
  t->take_focus();
  return Fl::run();
}
