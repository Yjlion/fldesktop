// fl-term: the menus, the tab menu and moving tabs between windows
#include "fld/i18n.h"
#include "term_app.h"


// ---- menus ----------------------------------------------------------------------

enum MenuId {
  M_COPY = 1, M_PASTE, M_NEW_WINDOW, M_ZOOM_IN, M_ZOOM_OUT, M_ZOOM_RESET, M_OPEN_FOLDER, M_ABOUT,
  M_CLOSE_WINDOW, M_NEW_TAB, M_CLOSE_TAB, M_NEXT_TAB, M_PREV_TAB, M_MOVE_LEFT, M_MOVE_RIGHT,
  M_TOGGLE_MENUBAR, M_TABS_AUTO, M_TABS_ALWAYS, M_TABS_NEVER, M_PREFS,
  M_SPLIT_H, M_SPLIT_V, M_CLOSE_PANE, M_BROADCAST, M_FIND, M_PROFILES,
  M_PROFILE = 100, // + index: New Tab with that profile
  M_SSH_CONNECT = 40, M_SSH_MANAGE, M_SSH_COPY_KEY, M_SSH_GEN_KEY, M_SSH_BROWSE,
};

static void menu_action(long id) {
  TermWidget *t = cur();
  switch (id) {
    case M_COPY: if (t) t->copy_selection(1); break;
    case M_PASTE: if (t) t->paste(1); break;
    case M_NEW_WINDOW: new_window(); break;
    case M_NEW_TAB: new_tab(); break;
    case M_CLOSE_TAB: close_tab(g.current); break;
    case M_NEXT_TAB: select_tab(g.current + 1); break;
    case M_PREV_TAB: select_tab(g.current - 1); break;
    case M_MOVE_LEFT: move_tab(-1); break;
    case M_MOVE_RIGHT: move_tab(1); break;
    case M_ZOOM_IN: if (t) t->set_font_size(t->font_size() + 1); break;
    case M_ZOOM_OUT: if (t) t->set_font_size(t->font_size() - 1); break;
    case M_ZOOM_RESET: if (t) t->set_font_size(g.set.font_size > 0 ? g.set.font_size : fld::mono_size()); break;
    case M_OPEN_FOLDER: {
      std::string d = t ? t->current_dir() : "";
      fld::spawn({"fl-files", d.empty() ? fld::home_dir() : d});
      break;
    }
    case M_ABOUT: fld::about_dialog(_("Terminal"), "utilities-terminal",
                                    _("A terminal emulator built with FLTK and libvterm.")); break;
    case M_CLOSE_WINDOW: g.win->hide(); break;
    case M_TOGGLE_MENUBAR: toggle_menubar(); break;
    case M_TABS_AUTO: set_tabs_mode(term::TABS_AUTO); break;
    case M_TABS_ALWAYS: set_tabs_mode(term::TABS_ALWAYS); break;
    case M_TABS_NEVER: set_tabs_mode(term::TABS_NEVER); break;
    case M_PREFS: preferences_dialog(); break;
    case M_SPLIT_H: split_pane(true); break;
    case M_SPLIT_V: split_pane(false); break;
    case M_BROADCAST:
      if (!g.tabs.empty()) g.tabs[(size_t)g.current].broadcast = !g.tabs[(size_t)g.current].broadcast;
      break;
    case M_CLOSE_PANE: if (t) close_pane(t); break;
    case M_FIND: search_bar(true); break;
    case M_PROFILES: profiles_dialog(); break;
    default:
      if (id >= M_PROFILE && id < M_PROFILE + (long)g.profiles.size()) new_tab(g.profiles[(size_t)(id - M_PROFILE)].name);
      break;
    case M_SSH_CONNECT: ssh_ui::connect_dialog(); break;
    case M_SSH_MANAGE: ssh_ui::manage_dialog(); break;
    case M_SSH_COPY_KEY: ssh_ui::copy_key_dialog(); break;
    case M_SSH_GEN_KEY: ssh_ui::generate_key(); break;
    case M_SSH_BROWSE: ssh_ui::browse_files_dialog(); break;
  }
}

static void menu_cb(Fl_Widget *, void *v) {
  // run after the menu has closed: some actions open dialogs or delete tabs
  Fl::add_timeout(0, [](void *id) { menu_action((long)id); }, v);
}

static std::vector<ssh::Profile> g_menu_profiles;
static std::vector<std::string> g_menu_mounts;
static std::vector<std::string> g_menu_labels; // must outlive the menus

static void ssh_profile_cb(Fl_Widget *, void *v) {
  long i = (long)v;
  if (i >= 0 && i < (long)g_menu_profiles.size()) ssh_ui::connect(g_menu_profiles[(size_t)i]);
}

static void unmount_cb(Fl_Widget *, void *v) {
  long i = (long)v;
  if (i >= 0 && i < (long)g_menu_mounts.size()) ssh_ui::unmount(g_menu_mounts[(size_t)i]);
}

static std::string menu_escape(const std::string &t) {
  std::string e;
  for (char c : t) {
    if (c == '/' || c == '\\' || c == '&' || c == '_' || c == '@') e += '\\';
    e += c;
  }
  return e;
}

typedef std::vector<Fl_Menu_Item> Items;
static void item(Items &m, const char *label, int shortcut, long id, int flags = 0) {
  m.push_back({label, shortcut, menu_cb, (void *)id, flags});
}
static void end_menu(Items &m) { m.push_back({nullptr}); }

// the SSH submenu, the same in the menu bar and the context menu
static void ssh_items(Items &m) {
  g_menu_profiles = ssh_ui::profiles();
  g_menu_mounts = ssh_ui::sshfs_mounts();
  item(m, _("Connect…"), FL_CTRL + FL_SHIFT + 's', M_SSH_CONNECT, FL_MENU_DIVIDER);
  for (size_t i = 0; i < g_menu_profiles.size() && i < 30; i++) {
    g_menu_labels.push_back(menu_escape(g_menu_profiles[i].name));
    m.push_back({g_menu_labels.back().c_str(), 0, ssh_profile_cb, (void *)(long)i});
  }
  if (!g_menu_profiles.empty()) m.back().flags |= FL_MENU_DIVIDER;
  item(m, _("Manage Connections…"), 0, M_SSH_MANAGE);
  item(m, _("Copy Public Key to Host…"), 0, M_SSH_COPY_KEY);
  item(m, _("Create SSH Key…"), 0, M_SSH_GEN_KEY);
  if (ssh_ui::have_sshfs()) {
    m.back().flags |= FL_MENU_DIVIDER;
    item(m, _("Browse Files (sshfs)…"), 0, M_SSH_BROWSE);
    if (!g_menu_mounts.empty()) {
      m.push_back({_("Unmount"), 0, nullptr, nullptr, FL_SUBMENU});
      for (size_t i = 0; i < g_menu_mounts.size(); i++) {
        g_menu_labels.push_back(menu_escape(fld::basename(g_menu_mounts[i])));
        m.push_back({g_menu_labels.back().c_str(), 0, unmount_cb, (void *)(long)i});
      }
      end_menu(m);
    }
  }
}

static void view_items(Items &m) {
  item(m, _("Show Menu Bar"), FL_CTRL + FL_SHIFT + 'm', M_TOGGLE_MENUBAR,
       FL_MENU_TOGGLE | (g.set.show_menubar ? FL_MENU_VALUE : 0));
  m.push_back({_("Show Tabs"), 0, nullptr, nullptr, FL_SUBMENU | FL_MENU_DIVIDER});
  item(m, _("With Two or More Tabs"), 0, M_TABS_AUTO, FL_MENU_RADIO | (g.set.tabs == term::TABS_AUTO ? FL_MENU_VALUE : 0));
  item(m, _("Always"), 0, M_TABS_ALWAYS, FL_MENU_RADIO | (g.set.tabs == term::TABS_ALWAYS ? FL_MENU_VALUE : 0));
  item(m, _("Never"), 0, M_TABS_NEVER, FL_MENU_RADIO | (g.set.tabs == term::TABS_NEVER ? FL_MENU_VALUE : 0));
  end_menu(m);
  item(m, _("Zoom In"), FL_CTRL + '=', M_ZOOM_IN);
  item(m, _("Zoom Out"), FL_CTRL + '-', M_ZOOM_OUT);
  item(m, _("Normal Size"), FL_CTRL + '0', M_ZOOM_RESET);
}

static void pane_items(Items &m) {
  bool split = !g.tabs.empty() && g.tabs[(size_t)g.current].panes.size() > 1;
  item(m, _("Split Side by Side"), FL_CTRL + FL_SHIFT + 'e', M_SPLIT_H);
  item(m, _("Split Above and Below"), FL_CTRL + FL_SHIFT + 'o', M_SPLIT_V);
  item(m, _("Close Pane"), split ? FL_CTRL + FL_SHIFT + 'w' : 0, M_CLOSE_PANE, split ? 0 : FL_MENU_INACTIVE);
  bool on = !g.tabs.empty() && g.tabs[(size_t)g.current].broadcast;
  item(m, _("Send Input to All Panes"), FL_CTRL + FL_SHIFT + 'i', M_BROADCAST,
       FL_MENU_TOGGLE | (on ? FL_MENU_VALUE : 0) | (split ? 0 : FL_MENU_INACTIVE));
}

static void profile_items(Items &m) {
  load_profiles();
  if (!g.profiles.empty()) {
    m.push_back({_("New Tab with Profile"), 0, nullptr, nullptr, FL_SUBMENU});
    for (size_t i = 0; i < g.profiles.size() && i < 30; i++) {
      g_menu_labels.push_back(menu_escape(g.profiles[i].name));
      m.push_back({g_menu_labels.back().c_str(), 0, menu_cb, (void *)(long)(M_PROFILE + (long)i)});
    }
    end_menu(m);
  }
  item(m, _("Profiles…"), 0, M_PROFILES, FL_MENU_DIVIDER);
}

static void tab_items(Items &m) {
  bool many = g.tabs.size() > 1;
  item(m, _("Next Tab"), FL_CTRL + FL_Page_Down, M_NEXT_TAB, many ? 0 : FL_MENU_INACTIVE);
  item(m, _("Previous Tab"), FL_CTRL + FL_Page_Up, M_PREV_TAB, (many ? 0 : FL_MENU_INACTIVE) | FL_MENU_DIVIDER);
  item(m, _("Move Tab Left"), FL_CTRL + FL_SHIFT + FL_Page_Up, M_MOVE_LEFT, g.current > 0 ? 0 : FL_MENU_INACTIVE);
  item(m, _("Move Tab Right"), FL_CTRL + FL_SHIFT + FL_Page_Down, M_MOVE_RIGHT,
       g.current + 1 < (int)g.tabs.size() ? 0 : FL_MENU_INACTIVE);
}

static Items build_menubar_items() {
  g_menu_labels.clear();
  g_menu_labels.reserve(128);
  Items m;
  m.push_back({"&File", 0, nullptr, nullptr, FL_SUBMENU});
  item(m, _("New Tab"), FL_CTRL + FL_SHIFT + 't', M_NEW_TAB);
  item(m, _("New Window"), FL_CTRL + FL_SHIFT + 'n', M_NEW_WINDOW, FL_MENU_DIVIDER);
  profile_items(m);
  pane_items(m);
  m.back().flags |= FL_MENU_DIVIDER;
  item(m, _("Open Folder"), 0, M_OPEN_FOLDER, FL_MENU_DIVIDER);
  item(m, _("Close Tab"), 0, M_CLOSE_TAB);
  item(m, _("Close Window"), FL_CTRL + FL_SHIFT + 'q', M_CLOSE_WINDOW);
  end_menu(m);
  m.push_back({"&Edit", 0, nullptr, nullptr, FL_SUBMENU});
  item(m, _("Copy"), FL_CTRL + FL_SHIFT + 'c', M_COPY);
  item(m, _("Paste"), FL_CTRL + FL_SHIFT + 'v', M_PASTE, FL_MENU_DIVIDER);
  item(m, _("Find…"), FL_CTRL + FL_SHIFT + 'f', M_FIND, FL_MENU_DIVIDER);
  item(m, _("Preferences…"), FL_CTRL + FL_SHIFT + 'p', M_PREFS);
  end_menu(m);
  m.push_back({"&View", 0, nullptr, nullptr, FL_SUBMENU});
  view_items(m);
  end_menu(m);
  m.push_back({"&Tabs", 0, nullptr, nullptr, FL_SUBMENU});
  tab_items(m);
  end_menu(m);
  m.push_back({"&SSH", 0, nullptr, nullptr, FL_SUBMENU});
  ssh_items(m);
  end_menu(m);
  m.push_back({"&Help", 0, nullptr, nullptr, FL_SUBMENU});
  item(m, _("About"), 0, M_ABOUT);
  end_menu(m);
  end_menu(m);
  return m;
}

// The menu bar rebuilds its menus when opened (SSH profiles and mounts change).
class TermMenuBar : public fld::MenuBar {
public:
  using fld::MenuBar::MenuBar;
  void rebuild() {
    items_ = build_menubar_items();
    menu(items_.data());
  }
  int handle(int e) override {
    if (e == FL_PUSH) rebuild();
    // shortcuts are handled by global_shortcuts()
    if (e == FL_SHORTCUT) return 0;
    return fld::MenuBar::handle(e);
  }

private:
  Items items_;
};

Fl_Menu_Bar *make_menubar(int X, int Y, int W, int H) {
  auto *m = new TermMenuBar(X, Y, W, H);
  m->rebuild();
  return m;
}

void show_menu(TermWidget *t, void *) {
  // a right click in a background tab is not possible; still make sure the
  // clicked terminal is the current one
  int i = index_of(t);
  if (i >= 0 && i != g.current) select_tab(i);
  g_menu_labels.clear();
  g_menu_labels.reserve(128);
  Items m;
  item(m, _("Copy"), FL_CTRL + FL_SHIFT + 'c', M_COPY);
  item(m, _("Paste"), FL_CTRL + FL_SHIFT + 'v', M_PASTE, FL_MENU_DIVIDER);
  item(m, _("New Tab"), FL_CTRL + FL_SHIFT + 't', M_NEW_TAB);
  item(m, _("New Window"), FL_CTRL + FL_SHIFT + 'n', M_NEW_WINDOW);
  item(m, _("Find…"), FL_CTRL + FL_SHIFT + 'f', M_FIND, FL_MENU_DIVIDER);
  pane_items(m);
  m.back().flags |= FL_MENU_DIVIDER;
  m.push_back({_("Profiles"), 0, nullptr, nullptr, FL_SUBMENU});
  profile_items(m);
  end_menu(m);
  item(m, _("Open Folder"), 0, M_OPEN_FOLDER, FL_MENU_DIVIDER);
  m.push_back({_("SSH"), 0, nullptr, nullptr, FL_SUBMENU | FL_MENU_DIVIDER});
  ssh_items(m);
  end_menu(m);
  if (g.tabs.size() > 1) {
    m.push_back({_("Tabs"), 0, nullptr, nullptr, FL_SUBMENU});
    tab_items(m);
    end_menu(m);
  }
  m.push_back({_("View"), 0, nullptr, nullptr, FL_SUBMENU | FL_MENU_DIVIDER});
  view_items(m);
  end_menu(m);
  item(m, _("Preferences…"), FL_CTRL + FL_SHIFT + 'p', M_PREFS);
  item(m, _("About"), 0, M_ABOUT, FL_MENU_DIVIDER);
  if (g.tabs.size() > 1) item(m, _("Close Tab"), FL_CTRL + FL_SHIFT + 'w', M_CLOSE_TAB);
  item(m, _("Close Window"), FL_CTRL + FL_SHIFT + 'q', M_CLOSE_WINDOW);
  end_menu(m);
  const Fl_Menu_Item *r = m[0].popup(Fl::event_x(), Fl::event_y());
  if (r && r->callback()) r->do_callback(g.win);
}

// ---- the tab bar's menu -------------------------------------------------------------

static void duplicate_tab(int i) {
  if (i < 0 || i >= (int)g.tabs.size()) return;
  TabSpec s = g.tabs[(size_t)i].spec;
  std::string dir = g.tabs[(size_t)i].term->current_dir();
  if (s.cmd.empty() && !dir.empty()) s.cwd = dir; // a shell: in its current folder
  if (TermWidget *t = add_tab(s)) {
    // next to the original
    int at = index_of(t);
    reorder_tab(at, std::min(i + 1, (int)g.tabs.size() - 1));
    select_tab(index_of(t));
  }
}

static void rename_tab(int i) {
  if (i < 0 || i >= (int)g.tabs.size()) return;
  Tab &tb = g.tabs[(size_t)i];
  std::string cur_name = !tb.custom.empty() ? tb.custom : tb.term->title();
  const char *r = fl_input("%s", _("Tab name (empty: the terminal's own title):"), cur_name.c_str());
  if (!r) return;
  // the tab may have closed while the dialog was open
  for (auto &t : g.tabs)
    if (&t == &tb) {
      t.custom = fld::trim(r);
      update_title();
    }
}

// opens a new window with what the tab runs, then closes the tab
void tab_to_window(int i) {
  if (i < 0 || i >= (int)g.tabs.size() || g.tabs.size() < 2) return;
  Tab &tb = g.tabs[(size_t)i];
  std::vector<std::string> argv{"fl-term"};
  std::string dir = tb.term->current_dir();
  if (!dir.empty()) { argv.push_back("--workdir"); argv.push_back(dir); }
  if (!tb.spec.title.empty()) { argv.push_back("--title"); argv.push_back(tb.spec.title); }
  if (!tb.spec.scheme.empty()) { argv.push_back("--scheme"); argv.push_back(tb.spec.scheme); }
  if (tb.spec.hold_on_error) argv.push_back("--hold-on-error");
  if (!tb.spec.cmd.empty()) {
    argv.push_back("-e");
    for (auto &a : tb.spec.cmd) argv.push_back(a);
  }
  // a shell's state cannot move: ask before ending a running program
  if (tb.term->has_children() &&
      fl_choice("%s", _("A program is still running in this tab. It ends when the tab moves to a new window."),
                _("Cancel"), _("Move"), nullptr) != 1)
    return;
  fld::spawn(argv);
  close_tab(i);
}

// ---- moving tabs to other fl-term windows: the new window starts the same
// command in the same folder (a running program cannot move along)

std::string export_tab(int i) {
  if (i < 0 || i >= (int)g.tabs.size()) return "";
  Tab &tb = g.tabs[(size_t)i];
  fld::Json j = fld::Json::object();
  fld::Json cmd = fld::Json::array();
  for (auto &a : tb.spec.cmd) cmd.push(a);
  j.set("cmd", cmd);
  std::string dir = tb.term->current_dir();
  j.set("cwd", dir.empty() ? tb.spec.cwd : dir);
  j.set("title", tb.spec.title);
  j.set("scheme", tb.spec.scheme);
  j.set("hold", tb.spec.hold);
  j.set("hold_on_error", tb.spec.hold_on_error);
  j.set("custom", tb.custom);
  return j.dump();
}

bool spec_from_state(const std::string &state, TabSpec &spec, std::string &custom) {
  fld::Json j;
  if (!fld::Json::parse(state, j) || !j.is_object()) return false;
  for (auto &a : j["cmd"].items()) spec.cmd.push_back(a.as_string());
  spec.cwd = j["cwd"].as_string();
  spec.title = j["title"].as_string();
  spec.scheme = j["scheme"].as_string();
  spec.hold = j["hold"].as_bool();
  spec.hold_on_error = j["hold_on_error"].as_bool();
  custom = j["custom"].as_string();
  return true;
}

bool import_tab(const std::string &state, int at) {
  TabSpec spec;
  std::string custom;
  if (!spec_from_state(state, spec, custom)) return false;
  TermWidget *t = add_tab(spec);
  if (!t) return false;
  int i = index_of(t);
  g.tabs[(size_t)i].custom = custom;
  int to = std::max(0, std::min((int)g.tabs.size() - 1, at));
  if (to != i) reorder_tab(i, to);
  select_tab(index_of(t));
  g.win->show();
  return true;
}

// the tab now runs in another window: close it here (ask first when a
// program still runs in it)
void tab_moved_away(int i) {
  if (i < 0 || i >= (int)g.tabs.size()) return;
  if (g.tabs[(size_t)i].term->has_children() &&
      fl_choice("%s", _("The tab was opened in the other window. A program is still running in this one; close it?"),
                _("Keep It"), _("Close"), nullptr) != 1)
    return;
  close_tab(i);
}

static void close_others(int keep) {
  if (keep < 0 || keep >= (int)g.tabs.size()) return;
  TermWidget *k = g.tabs[(size_t)keep].term;
  for (int i = (int)g.tabs.size() - 1; i >= 0; i--)
    if (g.tabs[(size_t)i].term != k) close_tab(i);
}

static void close_right(int from) {
  for (int i = (int)g.tabs.size() - 1; i > from; i--) close_tab(i);
}

void tab_menu(int i) {
  int n = (int)g.tabs.size();
  fld::Menu m;
  m.item(_("New Tab"), [] { new_tab(); }, 0, FL_CTRL + FL_SHIFT + 't');
  if (i >= 0) {
    if (i != g.current) select_tab(i);
    m.item(_("Duplicate Tab"), [i] { duplicate_tab(i); });
    m.item(_("Rename Tab…"), [i] { Fl::add_timeout(0, [](void *v) { rename_tab((int)(long)v); }, (void *)(long)i); });
    m.divider();
    m.item(_("Move Tab Left"), [i] { reorder_tab(i, i - 1); }, i > 0 ? 0 : FL_MENU_INACTIVE);
    m.item(_("Move Tab Right"), [i] { reorder_tab(i, i + 1); }, i + 1 < n ? 0 : FL_MENU_INACTIVE);
    m.item(_("Move to New Window"), [i] { Fl::add_timeout(0, [](void *v) { tab_to_window((int)(long)v); }, (void *)(long)i); },
           n > 1 ? 0 : FL_MENU_INACTIVE);
    m.divider();
    m.item(_("Open Folder"), [i] {
      std::string d = g.tabs[(size_t)i].term->current_dir();
      fld::spawn({"fl-files", d.empty() ? fld::home_dir() : d});
    });
    m.divider();
    m.item(_("Close Tab"), [i] { Fl::add_timeout(0, [](void *v) { close_tab((int)(long)v); }, (void *)(long)i); }, 0,
           FL_CTRL + FL_SHIFT + 'w');
    m.item(_("Close Other Tabs"), [i] { Fl::add_timeout(0, [](void *v) { close_others((int)(long)v); }, (void *)(long)i); },
           n > 1 ? 0 : FL_MENU_INACTIVE);
    m.item(_("Close Tabs to the Right"), [i] { Fl::add_timeout(0, [](void *v) { close_right((int)(long)v); }, (void *)(long)i); },
           i + 1 < n ? 0 : FL_MENU_INACTIVE);
  } else {
    m.item(_("New Window"), [] { new_window(); }, 0, FL_CTRL + FL_SHIFT + 'n');
  }
  m.popup();
}
