// fl-netsurf: a light web browser in fldesktop's look. NetSurf lays out and
// draws the pages (nsfl::View, extras/netsurf/fltk); this is the window
// around them: tabs, the toolbar and address bar, find, the status line,
// and the menu that opens the windows NetSurf draws itself (history,
// bookmarks, cookies, page information: extras/netsurf/fltk/corewindow.cpp).
//
// SPDX-License-Identifier: GPL-2.0-only
#include "fld/i18n.h"
#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Menu_Item.H>
#include <FL/fl_ask.H>
#include <FL/fl_draw.H>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "fld/file_dialog.h"
#include "fld/ini.h"
#include "fld/tab_bar.h"
#include "fld/theme.h"
#include "fld/util.h"
#include "fld/widgets.h"
#include "nsfl.h"

#ifndef FLD_NETSURF_RESOURCES
#define FLD_NETSURF_RESOURCES "/usr/share/fldesktop-netsurf"
#endif

namespace {

std::string config_dir() { return fld::config_home() + "/fldesktop/netsurf"; }
std::string settings_path() { return fld::config_home() + "/fldesktop/netsurf.ini"; }

std::string home_page() {
  fld::Ini ini;
  ini.load(settings_path());
  return ini.get("General", "Home", "about:welcome");
}

class Win;
std::vector<Win *> g_wins;
class App;
App *g_app;

// the address bar: Escape puts the page's address back
class UrlInput : public Fl_Input {
public:
  std::function<void()> on_escape;
  UrlInput(int x, int y, int w, int h) : Fl_Input(x, y, w, h) {}
  int handle(int e) override {
    if (e == FL_KEYBOARD && Fl::event_key() == FL_Escape && on_escape) {
      on_escape();
      return 1;
    }
    // Fl_Input's own Ctrl+D, Ctrl+H and Ctrl+I (delete, backspace, tab)
    // are the browser's shortcuts here: they go to the window
    if (e == FL_KEYBOARD && Fl::event_state(FL_CTRL) && !Fl::event_state(FL_ALT)) {
      int k = Fl::event_key();
      if (k == 'd' || k == 'h' || k == 'i') return 0;
    }
    int r = Fl_Input::handle(e);
    if (e == FL_FOCUS) insert_position(size(), 0); // select all on focus
    return r;
  }
};

class Win : public Fl_Double_Window {
public:
  static const int TAB_H = 32, TB = 42, STATUS_H = 22, FIND_H = 36;
  fld::TabBar *tabbar;
  fld::Toolbar *bar;
  fld::FlatButton *back_b, *fwd_b, *reload_b, *home_b, *menu_b, *site_b, *star_b;
  UrlInput *url;
  Fl_Group *content;
  Fl_Group *findbar;
  Fl_Input *find_input;
  Fl_Box *status;
  std::vector<nsfl::View *> tabs;
  int cur = -1;

  Win(int W, int H) : Fl_Double_Window(W, H, _("Web")) {
    const fld::Palette &p = fld::palette();
    tabbar = new fld::TabBar(0, 0, W, TAB_H);
    tabbar->empty_label = _("New Tab");
    tabbar->on_select = [this](int i) { select(i); };
    tabbar->on_close = [this](int i) { close_tab(i); };
    tabbar->on_new = [this] { new_tab(""); };
    tabbar->on_move = [this](int from, int to) {
      nsfl::View *v = tabs[(size_t)from];
      tabs.erase(tabs.begin() + from);
      tabs.insert(tabs.begin() + to, v);
      cur = to;
      refresh_tabs();
    };
    bar = new fld::Toolbar(0, TAB_H, W, TB);
    bar->color(p.bg2);
    back_b = bar->add_button("go-previous", _("Back (Alt+Left; right click: the list)"),
                             [](Fl_Widget *, void *d) { ((Win *)d)->back_forward_click(-1); }, this);
    fwd_b = bar->add_button("go-next", _("Forward (Alt+Right; right click: the list)"),
                            [](Fl_Widget *, void *d) { ((Win *)d)->back_forward_click(1); }, this);
    reload_b = bar->add_button("view-refresh", _("Reload (F5)"),
                               [](Fl_Widget *, void *d) { ((Win *)d)->reload_or_stop(); }, this);
    home_b = bar->add_button("go-home", _("Home (Alt+Home)"),
                             [](Fl_Widget *, void *d) { ((Win *)d)->load(home_page()); }, this);
    // the page's security in front of the address: page information
    site_b = bar->add_button("text-html", _("Page Information"),
                             [](Fl_Widget *, void *d) { ((Win *)d)->page_info(); }, this);
    int ux = bar->next_x() + 2;
    url = new UrlInput(ux, TAB_H + 7, W - ux - 84, 28);
    url->selection_color(p.selection); // the desktop's, not FLTK's navy
    url->when(FL_WHEN_ENTER_KEY_ALWAYS);
    url->callback([](Fl_Widget *, void *d) { ((Win *)d)->url_entered(); }, this);
    url->on_escape = [this] {
      if (view()) url->value(view()->url().c_str());
      if (view()) view()->canvas_focus();
    };
    bar->add_widget(url);
    star_b = new fld::FlatButton(W - 80, TAB_H + 5, 36, 32);
    star_b->icon_name("non-starred");
    star_b->tooltip(_("Bookmark This Page (Ctrl+D)"));
    star_b->callback([](Fl_Widget *, void *d) { ((Win *)d)->toggle_bookmark(); }, this);
    menu_b = new fld::FlatButton(W - 44, TAB_H + 5, 36, 32);
    menu_b->icon_name("open-menu");
    menu_b->tooltip(_("Menu"));
    menu_b->callback([](Fl_Widget *, void *d) { ((Win *)d)->main_menu(); }, this);
    bar->end();
    bar->resizable(url);
    int cy = TAB_H + TB;
    content = new Fl_Group(0, cy, W, H - cy - STATUS_H);
    content->end();
    findbar = new Fl_Group(0, H - STATUS_H - FIND_H, W, FIND_H);
    findbar->box(FL_FLAT_BOX);
    findbar->color(p.bg2);
    find_input = new fld::SearchInput(8, H - STATUS_H - FIND_H + 5, 260, 26, _("Find in page"));
    find_input->selection_color(p.selection);
    find_input->when(FL_WHEN_CHANGED | FL_WHEN_ENTER_KEY_ALWAYS);
    find_input->callback([](Fl_Widget *, void *d) {
      Win *w = (Win *)d;
      w->find(!Fl::event_state(FL_SHIFT));
    }, this);
    auto *prev = new fld::FlatButton(272, H - STATUS_H - FIND_H + 3, 32, 30);
    prev->icon_name("go-up");
    prev->tooltip(_("Previous (Shift+Enter)"));
    prev->callback([](Fl_Widget *, void *d) { ((Win *)d)->find(false); }, this);
    auto *next = new fld::FlatButton(306, H - STATUS_H - FIND_H + 3, 32, 30);
    next->icon_name("go-down");
    next->tooltip(_("Next (Enter)"));
    next->callback([](Fl_Widget *, void *d) { ((Win *)d)->find(true); }, this);
    auto *fill = new Fl_Box(340, H - STATUS_H - FIND_H, W - 380, FIND_H);
    auto *close = new fld::FlatButton(W - 38, H - STATUS_H - FIND_H + 3, 32, 30);
    close->icon_name("window-close");
    close->tooltip(_("Close (Escape)"));
    close->callback([](Fl_Widget *, void *d) { ((Win *)d)->hide_find(); }, this);
    findbar->end();
    findbar->resizable(fill);
    findbar->hide();
    status = new Fl_Box(0, H - STATUS_H, W, STATUS_H);
    status->box(FL_FLAT_BOX);
    status->color(p.bg2);
    status->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT | FL_ALIGN_CLIP);
    status->labelsize(std::max(11, fld::ui_font_size() - 2));
    end();
    resizable(content);
    size_range(420, 300);
    fld::set_window_icon(this, "fl-netsurf");
    xclass("fl-netsurf");
    g_wins.push_back(this);
  }

  ~Win() override { g_wins.erase(std::remove(g_wins.begin(), g_wins.end(), this), g_wins.end()); }

  nsfl::View *view() const { return cur >= 0 && cur < (int)tabs.size() ? tabs[(size_t)cur] : nullptr; }

  // the content area without the find bar
  void layout_content() {
    int top = TAB_H + TB, bottom = h() - STATUS_H - (findbar->visible() ? FIND_H : 0);
    content->resize(0, top, w(), bottom - top);
    for (auto *v : tabs) v->resize(0, top, w(), bottom - top);
    findbar->resize(0, h() - STATUS_H - FIND_H, w(), FIND_H);
    init_sizes();
    redraw();
  }

  void resize(int X, int Y, int W, int H) override {
    Fl_Double_Window::resize(X, Y, W, H);
    layout_content();
  }

  nsfl::View *add_tab(bool foreground) {
    content->begin();
    auto *v = new nsfl::View(content->x(), content->y(), content->w(), content->h());
    content->end();
    int at = cur >= 0 ? cur + 1 : (int)tabs.size();
    tabs.insert(tabs.begin() + at, v);
    if (foreground || cur < 0) select(at);
    else {
      v->hide();
      refresh_tabs();
    }
    return v;
  }

  void select(int i) {
    if (i < 0 || i >= (int)tabs.size()) return;
    cur = i;
    for (size_t k = 0; k < tabs.size(); k++) {
      if ((int)k == i) tabs[k]->show();
      else tabs[k]->hide();
    }
    refresh_tabs();
    refresh_bar();
  }

  void refresh_tabs() {
    std::vector<fld::TabInfo> info;
    for (auto *v : tabs) {
      fld::TabInfo t;
      t.label = v->title().empty() ? v->url() : v->title();
      t.tooltip = v->url();
      t.busy = v->loading();
      info.push_back(t);
    }
    tabbar->set_tabs(info, cur);
    nsfl::View *v = view();
    std::string t = v && !v->title().empty() ? fld::format(_("%s – Web"), {v->title()}) : std::string(_("Web"));
    copy_label(t.c_str());
  }

  void refresh_bar() {
    nsfl::View *v = view();
    if (!v) return;
    if (Fl::focus() != url) url->value(v->url().c_str());
    if (v->can_back()) back_b->activate();
    else back_b->deactivate();
    if (v->can_forward()) fwd_b->activate();
    else fwd_b->deactivate();
    reload_b->icon_name(v->loading() ? "process-stop" : "view-refresh");
    reload_b->tooltip(v->loading() ? _("Stop (Escape)") : _("Reload (F5)"));
    status->copy_label(fld::escape_at(v->status()).c_str());
    refresh_site();
  }

  // the icon in front of the address and the bookmark star
  void refresh_site() {
    nsfl::View *v = view();
    if (!v) return;
    const char *icon = "text-html", *tip = _("Page Information");
    switch (nsfl::page_state(v)) {
    case nsfl::PageState::Secure: icon = "security-high", tip = _("Secure Connection: Page Information"); break;
    case nsfl::PageState::Warning:
      icon = "security-medium", tip = _("Secure Connection with Problems: Page Information");
      break;
    case nsfl::PageState::Insecure: icon = "security-low", tip = _("Not Secure: Page Information"); break;
    case nsfl::PageState::Local: icon = "folder", tip = _("A File on This Computer: Page Information"); break;
    default: break;
    }
    site_b->icon_name(icon);
    site_b->tooltip(tip);
    bool on = nsfl::bookmarked(v);
    star_b->icon_name(on ? "starred" : "non-starred");
    star_b->tooltip(on ? _("Remove the Bookmark (Ctrl+D)") : _("Bookmark This Page (Ctrl+D)"));
    bar->redraw();
  }

  void page_info() {
    if (view()) nsfl::show_page_info(view());
  }

  void toggle_bookmark() {
    nsfl::View *v = view();
    if (!v || v->url().empty()) return;
    bool on = nsfl::bookmarked(v);
    if (!nsfl::bookmark(v, !on)) status->copy_label(_("The bookmark could not be saved"));
    else status->copy_label(on ? _("Bookmark removed") : _("Bookmarked"));
    refresh_site();
  }

  // a click on Back or Forward goes there; a right click shows the list
  void back_forward_click(int d) {
    if (Fl::event_button() == FL_RIGHT_MOUSE) {
      if (view()) nsfl::show_local_history(view());
      return;
    }
    go(d);
  }

  void new_tab(const std::string &u) {
    // the core makes the view through App::create_view
    nsfl::open(u.empty() ? home_page() : u, view(), true);
    if (u.empty()) {
      url->value("");
      url->take_focus();
    }
  }

  void close_tab(int i) {
    if (i < 0 || i >= (int)tabs.size()) return;
    tabs[(size_t)i]->close(); // App::view_closed takes it out
  }

  void remove_view(nsfl::View *v) {
    auto it = std::find(tabs.begin(), tabs.end(), v);
    if (it == tabs.end()) return;
    int i = (int)(it - tabs.begin());
    tabs.erase(it);
    content->remove(v);
    Fl::delete_widget(v);
    if (tabs.empty()) {
      cur = -1;
      hide();
      Fl::delete_widget(this);
      return;
    }
    if (cur >= (int)tabs.size() || i < cur) cur = std::max(0, cur - 1);
    select(cur);
  }

  void load(const std::string &u) {
    if (view()) view()->navigate(u);
  }

  void url_entered() {
    std::string t = fld::trim(url->value());
    if (t.empty()) return;
    std::string u = nsfl::omni_url(t);
    if (!u.empty()) load(u);
    if (view()) view()->canvas_focus();
  }

  void go(int d) {
    if (!view()) return;
    if (d < 0) view()->back();
    else view()->forward();
  }

  void reload_or_stop() {
    if (!view()) return;
    if (view()->loading()) view()->stop();
    else view()->reload();
  }

  void show_find() {
    if (!findbar->visible()) {
      findbar->show();
      layout_content();
    }
    find_input->take_focus();
    find_input->insert_position(find_input->size(), 0);
  }

  void hide_find() {
    if (!findbar->visible()) return;
    findbar->hide();
    find_input->color(FL_BACKGROUND2_COLOR);
    if (view()) {
      view()->find_clear();
      view()->canvas_focus();
    }
    layout_content();
  }

  void find(bool forwards) {
    if (!view()) return;
    std::string t = find_input->value();
    if (t.empty()) {
      view()->find_clear();
      find_input->color(FL_BACKGROUND2_COLOR);
      find_input->redraw();
      return;
    }
    view()->find(t, forwards, false);
  }

  void zoom(double factor) {
    if (!view()) return;
    double z = factor == 0 ? 1.0 : std::max(0.3, std::min(3.0, view()->zoom() * factor));
    view()->zoom(z);
  }

  void main_menu();

  int handle(int e) override {
    if (e == FL_SHORTCUT || e == FL_KEYBOARD) {
      int k = Fl::event_key();
      bool ctrl = Fl::event_state(FL_CTRL), alt = Fl::event_state(FL_ALT), shift = Fl::event_state(FL_SHIFT);
      if (ctrl && k == 't') return new_tab(""), 1;
      if (ctrl && k == 'n') return open_window(""), 1;
      if (ctrl && k == 'w') return close_tab(cur), 1;
      if (ctrl && k == 'q') return quit_all(), 1;
      if (ctrl && k == 'l') return url->take_focus(), url->insert_position(url->size(), 0), 1;
      if (ctrl && k == 'f') return show_find(), 1;
      if (ctrl && k == 'd') return toggle_bookmark(), 1;
      if (ctrl && !shift && k == 'h') return nsfl::show_history(), 1;
      if (ctrl && shift && (k == 'o' || k == 'b')) return nsfl::show_bookmarks(), 1;
      if (ctrl && shift && k == 'h') return view() && (nsfl::show_local_history(view()), true), 1;
      if (ctrl && k == 'i') return page_info(), 1;
      if ((ctrl && k == 'r') || k == FL_F + 5) return view() && (view()->reload(), true), 1;
      if (alt && k == FL_Left) return go(-1), 1;
      if (alt && k == FL_Right) return go(1), 1;
      if (alt && k == FL_Home) return load(home_page()), 1;
      if (ctrl && k == FL_Tab && !tabs.empty())
        return select((cur + (shift ? (int)tabs.size() - 1 : 1)) % (int)tabs.size()), 1;
      if (ctrl && (k == '=' || k == '+' || k == FL_KP + '+')) return zoom(1.1), 1;
      if (ctrl && (k == '-' || k == FL_KP + '-')) return zoom(1 / 1.1), 1;
      if (ctrl && k == '0') return zoom(0), 1;
      if (k == FL_Escape && findbar->visible()) return hide_find(), 1;
      if (k == FL_Escape && view() && view()->loading()) return view()->stop(), 1;
      if (e == FL_KEYBOARD && k == FL_Enter && Fl::focus() == find_input) return find(!shift), 1;
    }
    return Fl_Double_Window::handle(e);
  }

  void hide() override {
    // closing the window closes its pages; the last window ends the program
    std::vector<nsfl::View *> all = tabs;
    for (auto *v : all) v->close();
    Fl_Double_Window::hide();
  }

  static void open_window(const std::string &u);
  static void quit_all();
};

class App : public nsfl::Host {
public:
  Win *next_window = nullptr; // a window waiting for its first page

  Win *window_of(nsfl::View *v) {
    for (auto *w : g_wins)
      if (std::find(w->tabs.begin(), w->tabs.end(), v) != w->tabs.end()) return w;
    return nullptr;
  }

  nsfl::View *create_view(nsfl::View *opener, bool tab, bool foreground) override {
    Win *w = nullptr;
    if (opener && tab) w = window_of(opener);
    if (!w && next_window) {
      w = next_window;
      next_window = nullptr;
    }
    if (!w) {
      w = new Win(1000, 720);
      w->show();
    }
    return w->add_tab(foreground || !tab);
  }

  void view_closed(nsfl::View *v) override {
    if (Win *w = window_of(v)) w->remove_view(v);
    else Fl::delete_widget(v);
  }

  void title_changed(nsfl::View *v, const std::string &) override {
    if (Win *w = window_of(v)) w->refresh_tabs();
  }
  void url_changed(nsfl::View *v, const std::string &) override {
    if (Win *w = window_of(v))
      if (w->view() == v) w->refresh_bar();
  }
  void status_changed(nsfl::View *v, const std::string &) override {
    if (Win *w = window_of(v))
      if (w->view() == v) w->status->copy_label(fld::escape_at(v->status()).c_str());
  }
  void loading_changed(nsfl::View *v, bool) override {
    if (Win *w = window_of(v)) {
      w->refresh_tabs();
      if (w->view() == v) w->refresh_bar();
    }
  }
  void find_result(nsfl::View *v, bool found) override {
    Win *w = window_of(v);
    if (!w || w->view() != v) return;
    w->find_input->color(found ? FL_BACKGROUND2_COLOR : fl_color_average(FL_RED, FL_BACKGROUND2_COLOR, 0.25f));
    w->find_input->redraw();
  }

  void context_menu(nsfl::View *v, const std::string &link, const std::string &image) override {
    Win *w = window_of(v);
    if (!w) return;
    std::vector<Fl_Menu_Item> m;
    enum { OPEN_TAB = 1, OPEN_WINDOW, COPY_LINK, SAVE_LINK, COPY_IMAGE, SAVE_IMAGE, BACK, FORWARD, RELOAD, COPY,
           SELECT_ALL };
    auto add = [&](const char *t, long id, int flags = 0) {
      Fl_Menu_Item it{};
      it.text = t;
      it.user_data_ = (void *)id;
      it.flags = flags;
      m.push_back(it);
    };
    if (!link.empty()) {
      add(_("Open Link in New Tab"), OPEN_TAB);
      add(_("Open Link in New Window"), OPEN_WINDOW);
      add(_("Copy Link Address"), COPY_LINK);
      add(_("Save Link As File"), SAVE_LINK, FL_MENU_DIVIDER);
    }
    if (!image.empty()) {
      add(_("Copy Image Address"), COPY_IMAGE);
      add(_("Save Image"), SAVE_IMAGE, FL_MENU_DIVIDER);
    }
    add(_("Back"), BACK, v->can_back() ? 0 : FL_MENU_INACTIVE);
    add(_("Forward"), FORWARD, v->can_forward() ? 0 : FL_MENU_INACTIVE);
    add(_("Reload"), RELOAD, FL_MENU_DIVIDER);
    add(_("Copy"), COPY);
    add(_("Select All"), SELECT_ALL);
    m.push_back(Fl_Menu_Item{});
    const Fl_Menu_Item *r = m[0].popup(Fl::event_x(), Fl::event_y());
    if (!r) return;
    switch ((long)r->user_data()) {
    case OPEN_TAB: nsfl::open(link, v, true); break;
    case OPEN_WINDOW: Win::open_window(link); break;
    case COPY_LINK: Fl::copy(link.c_str(), (int)link.size(), 1); break;
    case SAVE_LINK: v->download(link); break;
    case COPY_IMAGE: Fl::copy(image.c_str(), (int)image.size(), 1); break;
    case SAVE_IMAGE: v->download(image); break;
    case BACK: v->back(); break;
    case FORWARD: v->forward(); break;
    case RELOAD: v->reload(); break;
    case COPY: v->copy(); break;
    case SELECT_ALL: v->select_all(); break;
    }
  }

  // downloads go to the Downloads folder, under a name not taken yet
  std::string download_path(const std::string &name, const std::string &, unsigned long long) override {
    std::string dir = fld::user_dir("DOWNLOAD");
    if (dir.empty()) dir = fld::home_dir() + "/Downloads";
    fld::mkdir_p(dir);
    std::string base = fld::basename(name.empty() ? "download" : name);
    if (base.empty() || base == "." || base == "..") base = "download";
    std::string stem = base, ext;
    size_t dot = base.rfind('.');
    if (dot != std::string::npos && dot > 0) stem = base.substr(0, dot), ext = base.substr(dot);
    std::string p = dir + "/" + base;
    for (int i = 2; fld::file_exists(p) && i < 1000; i++) p = dir + "/" + stem + " (" + std::to_string(i) + ")" + ext;
    for (auto *w : g_wins) w->status->copy_label(fld::escape_at(fld::format(_("Downloading %s…"), {fld::basename(p)})).c_str());
    return p;
  }

  void download_done(const std::string &path, bool ok, const std::string &error) override {
    std::string msg = ok ? fld::format(_("Saved %s"), {path})
                     : error.empty() ? fld::format(_("Download failed: %s"), {fld::basename(path)})
                                     : fld::format(_("Download failed: %1 (%2)"), {fld::basename(path), error});
    for (auto *w : g_wins) w->status->copy_label(fld::escape_at(msg).c_str());
  }

  std::string choose_file() override {
    fld::FileDialogOptions o;
    o.title = _("Choose a File");
    fld::FileDialogResult r = fld::run_file_dialog(o);
    return r.ok && !r.paths.empty() ? r.paths[0] : "";
  }
};

void Win::open_window(const std::string &u) {
  Win *w = new Win(1000, 720);
  w->show();
  g_app->next_window = w;
  if (!nsfl::open(u.empty() ? home_page() : u)) {
    g_app->next_window = nullptr;
    w->hide();
    Fl::delete_widget(w);
  }
}

void Win::quit_all() {
  std::vector<Win *> all = g_wins;
  for (auto *w : all) w->hide();
  nsfl::quit();
}

void Win::main_menu() {
  enum { NEW_TAB = 1, NEW_WINDOW, FIND, ZOOM_IN, ZOOM_OUT, ZOOM_RESET, SET_HOME, ABOUT, QUIT, BOOKMARK, BOOKMARKS,
         HISTORY, LOCAL_HISTORY, COOKIES, PAGE_INFO };
  bool on = view() && nsfl::bookmarked(view());
  Fl_Menu_Item m[] = {
      {_("New Tab"), FL_CTRL + 't', nullptr, (void *)NEW_TAB},
      {_("New Window"), FL_CTRL + 'n', nullptr, (void *)NEW_WINDOW, FL_MENU_DIVIDER},
      {on ? _("Remove Bookmark") : _("Bookmark This Page"), FL_CTRL + 'd', nullptr, (void *)BOOKMARK},
      {_("Bookmarks"), FL_CTRL + FL_SHIFT + 'o', nullptr, (void *)BOOKMARKS},
      {_("History"), FL_CTRL + 'h', nullptr, (void *)HISTORY},
      {_("Back and Forward…"), FL_CTRL + FL_SHIFT + 'h', nullptr, (void *)LOCAL_HISTORY},
      {_("Cookies"), 0, nullptr, (void *)COOKIES},
      {_("Page Information"), FL_CTRL + 'i', nullptr, (void *)PAGE_INFO, FL_MENU_DIVIDER},
      {_("Find in Page…"), FL_CTRL + 'f', nullptr, (void *)FIND, FL_MENU_DIVIDER},
      {_("Zoom In"), FL_CTRL + '=', nullptr, (void *)ZOOM_IN},
      {_("Zoom Out"), FL_CTRL + '-', nullptr, (void *)ZOOM_OUT},
      {_("Actual Size"), FL_CTRL + '0', nullptr, (void *)ZOOM_RESET, FL_MENU_DIVIDER},
      {_("Use This Page as Home Page"), 0, nullptr, (void *)SET_HOME, FL_MENU_DIVIDER},
      {_("About"), 0, nullptr, (void *)ABOUT},
      {_("Quit"), FL_CTRL + 'q', nullptr, (void *)QUIT},
      {nullptr}};
  const Fl_Menu_Item *r = m[0].popup(menu_b->x(), menu_b->y() + menu_b->h());
  if (!r) return;
  switch ((long)r->user_data()) {
  case NEW_TAB: new_tab(""); break;
  case NEW_WINDOW: open_window(""); break;
  case FIND: show_find(); break;
  case BOOKMARK: toggle_bookmark(); break;
  case BOOKMARKS: nsfl::show_bookmarks(); break;
  case HISTORY: nsfl::show_history(); break;
  case LOCAL_HISTORY:
    if (view()) nsfl::show_local_history(view());
    break;
  case COOKIES: nsfl::show_cookies(); break;
  case PAGE_INFO: page_info(); break;
  case ZOOM_IN: zoom(1.1); break;
  case ZOOM_OUT: zoom(1 / 1.1); break;
  case ZOOM_RESET: zoom(0); break;
  case SET_HOME:
    if (view() && !view()->url().empty()) {
      fld::Ini ini;
      ini.load(settings_path());
      ini.set("General", "Home", view()->url());
      fld::mkdir_p(fld::dirname(settings_path()));
      ini.save(settings_path());
    }
    break;
  case ABOUT:
    fld::about_dialog(_("Web (NetSurf)"), "fl-netsurf",
                      _("A light web browser: NetSurf's page engine in the desktop's look.\n"
                      "NetSurf is free software by the NetSurf developers (GPL 2)."));
    break;
  case QUIT: quit_all(); break;
  }
}

} // namespace

int main(int argc, char **argv) {
  std::vector<std::string> urls;
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "-h" || a == "--help") {
      printf("Usage: fl-netsurf [URL or file...]\nA web browser built on NetSurf, in fldesktop's look.\n");
      return 0;
    }
    if (!a.empty() && a[0] != '-') {
      // a file on disk opens as a file: address
      if (a.find("://") == std::string::npos && fld::file_exists(a)) {
        char *rp = realpath(a.c_str(), nullptr);
        if (rp) {
          a = std::string("file://") + rp;
          free(rp);
        }
      }
      urls.push_back(a);
    }
  }
  fld::init_app("fl-netsurf", 1, argv);
  const char *res_env = getenv("FLD_NETSURF_RESOURCES");
  std::string res = res_env && *res_env ? res_env : FLD_NETSURF_RESOURCES;
  fld::mkdir_p(config_dir());
  std::string cache = fld::cache_home() + "/fldesktop-netsurf";
  fld::mkdir_p(cache);
  App app;
  g_app = &app;
  int nargc = 1;
  if (!nsfl::init(nargc, argv, &app, res, config_dir(), cache)) {
    fl_alert(_("The web browser could not start: NetSurf's resources were not found in %s."), res.c_str());
    return 1;
  }
  if (urls.empty()) urls.push_back("");
  Win *w = new Win(1000, 720);
  w->show(); // not show(argc, argv): it resets the theme colors (menus turn navy)
  app.next_window = w;
  nsfl::open(urls[0].empty() ? home_page() : nsfl::omni_url(urls[0]));
  for (size_t i = 1; i < urls.size(); i++) nsfl::open(nsfl::omni_url(urls[i]), w->view(), true);
  nsfl::run();
  nsfl::finish();
  return 0;
}
