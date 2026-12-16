// fldesktop's FLTK front end for NetSurf: what a program (fl-netsurf) uses.
// NetSurf renders the pages; a View is the FLTK widget that shows one.
//
// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <FL/Fl_Group.H>
#include <FL/Fl_Scrollbar.H>

#include <string>

struct browser_window;

namespace nsfl {

class View;
class Canvas;

// What the program around the views does for them: it places them (tabs),
// shows their title, address and status, and asks where downloads go.
class Host {
public:
  virtual ~Host() = default;
  // A page opens: in a new tab next to `opener` (nullptr: the first view of
  // a new window). The host makes the View, places it and returns it.
  virtual View *create_view(View *opener, bool tab, bool foreground) = 0;
  // the core closed the view's browser window: remove it (Fl::delete_widget)
  virtual void view_closed(View *v) = 0;
  virtual void title_changed(View *, const std::string &) {}
  virtual void url_changed(View *, const std::string &) {}
  virtual void status_changed(View *, const std::string &) {}
  virtual void loading_changed(View *, bool) {}
  // right click on the page (screen coordinates in Fl::event_x_root())
  virtual void context_menu(View *, const std::string &link, const std::string &image) {}
  virtual void find_result(View *, bool found) {}
  // where to save a download ("": cancel), and how it ended
  virtual std::string download_path(const std::string &name, const std::string &mime, unsigned long long size) = 0;
  virtual void download_done(const std::string &path, bool ok, const std::string &error) {}
  // a file for an <input type=file> ("": none)
  virtual std::string choose_file() { return ""; }
};

// Sets the core up. resources: NetSurf's resource folders, ':'-separated;
// config_dir keeps Choices, Cookies and URLs; cache_dir the disk cache.
bool init(int &argc, char **argv, Host *host, const std::string &resources, const std::string &config_dir,
          const std::string &cache_dir);
// The event loop: FLTK's and the core's (fetches, timers), until quit() or
// until no window is shown.
void run();
void quit();
// saves cookies and history and shuts the core down
void finish();

// Opens url ("" : the home page) in a new browser window; the host's
// create_view places it. With an opener and tab, as a tab next to it.
bool open(const std::string &url, View *opener = nullptr, bool tab = false);
// what was typed in an address bar as an address (else a web search)
std::string omni_url(const std::string &text);

// The windows the core draws (corewindow.cpp). History, Bookmarks and
// Cookies are one window each; page info and the local (back and forward)
// history belong to a page and close with it.
void show_history();
void show_bookmarks();
void show_cookies(const std::string &search = "");
void show_local_history(View *v);
void show_page_info(View *v);
// the page's security, for the button in front of the address
enum class PageState { Internal, Local, Insecure, Warning, Secure };
PageState page_state(View *v);
bool bookmarked(View *v);
// adds the page to the bookmarks (or takes it out); false: failed
bool bookmark(View *v, bool add);

// for the front end's own units: the core's drawing goes into this area
// (window coordinates); end takes its clip away
void draw_area_begin(int x, int y, int w, int h);
void draw_area_end();
// closes the page info and local history of a view that goes
void close_core_windows(View *v);

class View : public Fl_Group {
public:
  View(int x, int y, int w, int h);
  ~View() override;

  void navigate(const std::string &url);
  void back();
  void forward();
  bool can_back() const;
  bool can_forward() const;
  void reload();
  void stop();
  bool loading() const { return loading_; }
  // closes the page; the host's view_closed() follows
  void close();
  void zoom(double z);
  double zoom() const;
  // find in page; clear: the highlights go
  void find(const std::string &text, bool forwards, bool match_case);
  void find_clear();
  void copy();
  void select_all();
  void download(const std::string &url);
  // gives the keyboard to the page
  void canvas_focus();
  const std::string &title() const { return title_; }
  const std::string &url() const { return url_; }
  const std::string &status() const { return status_; }

  int handle(int event) override;
  void resize(int x, int y, int w, int h) override;

  // the core's side (view.cpp)
  struct browser_window *bw = nullptr;
  std::string title_, url_, status_;
  bool loading_ = false;
  int caret_x = 0, caret_y = 0, caret_h = 0;
  int mouse_state = 0, press_x = 0, press_y = 0;
  bool dragged = false;
  int extent_w = 0, extent_h = 0;
  void scroll_to(int sx, int sy);
  int scroll_x() const;
  int scroll_y() const;
  void update_extent();
  Canvas *canvas;
  Fl_Scrollbar *vbar, *hbar;
  void layout_children();
};

} // namespace nsfl
