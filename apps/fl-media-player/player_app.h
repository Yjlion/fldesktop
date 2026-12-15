// fl-media-player: what main.cpp, player_controls.cpp, player_playlist.cpp
// and player_menu.cpp share
//   main.cpp             the window, MPRIS, keys and mouse, main
//   player_controls.cpp  opening files and URLs, the transport controls
//   player_playlist.cpp  the playlist sidebar
//   player_menu.cpp      the menu, the equalizer and the web videos dialogs
#pragma once
#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Return_Button.H>
#include <functional>
#include <map>
#include <memory>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_File_Chooser.H>
#include <FL/Fl_Hold_Browser.H>
#include <FL/Fl_Menu_Item.H>
#include <FL/Fl_Slider.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Button.H>
#include <FL/fl_ask.H>
#include <FL/fl_draw.H>

#include <cmath>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>

#include "fld/config_watch.h"
#include "fld/icons.h"
#include "fld/ini.h"
#include "fld/theme.h"
#include "fld/util.h"
#include "fld/widgets.h"
#include "fld/window_size.h"
#include "idle_inhibit.h"
#include "gst_player.h"
#include "webhelpers.h"
#include "playlist_util.h"
#include "video_util.h"
#ifdef FLD_HAVE_MPRIS
#include "mpris_server.h"
#endif

// the controls: a row with the times and the seek bar, a row of buttons
const int BAR = 78;
const int SIDE = 300; // the playlist sidebar

struct Settings {
  double volume = 100;
  bool resume = true;
  bool playlist = false; // the sidebar shows
  bool shuffle = false;
  int repeat = 0;        // media::Repeat
  bool replaygain = true; // volume levelling from ReplayGain tags
  std::vector<double> eq = std::vector<double>(10, 0.0); // the equalizer, dB
  std::string theme = "auto"; // auto (the desktop's), light or dark
};
extern Settings S;

inline std::string settings_path() { return fld::fld_config_dir() + "/media-player.ini"; }

inline void load_settings() {
  fld::Ini c;
  // fl-video kept its settings in video.ini
  if (!c.load(settings_path())) c.load(fld::fld_config_dir() + "/video.ini");
  S.volume = std::max(0.0, std::min(130.0, c.get_double("Video", "Volume", 100)));
  S.resume = c.get_bool("Video", "ResumePlayback", true);
  S.playlist = c.get_bool("Player", "ShowPlaylist", false);
  S.shuffle = c.get_bool("Player", "Shuffle", false);
  S.repeat = std::max(0, std::min(2, c.get_int("Player", "Repeat", 0)));
  S.replaygain = c.get_bool("Player", "ReplayGain", true);
  auto eq = fld::split(c.get("Player", "Equalizer", ""), ',');
  for (size_t i = 0; i < eq.size() && i < 10; i++) S.eq[i] = atof(eq[i].c_str());
  S.theme = fld::lower(fld::trim(c.get("Player", "Theme", "auto")));
  if (S.theme != "light" && S.theme != "dark") S.theme = "auto";
}

inline void save_settings() {
  fld::Ini c;
  c.load(settings_path());
  c.set_int("Video", "Volume", (int)std::lround(S.volume));
  c.set_bool("Video", "ResumePlayback", S.resume);
  c.set_bool("Player", "ShowPlaylist", S.playlist);
  c.set_bool("Player", "Shuffle", S.shuffle);
  c.set_int("Player", "Repeat", S.repeat);
  c.set_bool("Player", "ReplayGain", S.replaygain);
  std::string eq;
  for (size_t i = 0; i < S.eq.size(); i++) {
    char b[16];
    snprintf(b, sizeof b, "%s%.1f", i ? "," : "", S.eq[i]);
    eq += b;
  }
  c.set("Player", "Equalizer", eq);
  c.set("Player", "Theme", S.theme);
  c.save(settings_path());
}

// ---------------------------------------------------------------------------

class VideoWindow;
extern VideoWindow *g_win;
extern Player *g_player;
extern fgst::FrameView *g_surface;
extern Fl_Group *g_bar;
extern fld::Slider *g_seek, *g_vol;
extern Fl_Box *g_time;     // elapsed
extern Fl_Button *g_total; // the length, or the time left
extern bool g_show_left;  // g_total shows the time left (click it)
extern fld::FlatButton *g_prev, *g_next, *g_mute, *g_full, *g_menu;
extern bool g_fullscreen, g_bar_visible, g_force_sw;
// OpenGL (Mesa: tens of MB) waits for the first video; music and an empty
// window need only the software surface
extern bool g_gl_deferred;
extern bool g_seeking;
// the playlist sidebar
extern Fl_Group *g_side;
extern Fl_Hold_Browser *g_list;
extern fld::FlatButton *g_shuffle_btn, *g_repeat_btn, *g_list_btn;
void fill_playlist();
void update_mpris();

void layout();
void restyle();
void set_theme(const std::string &t);
void update_play_button();
void show_menu(int x, int y);
void toggle_fullscreen();

// the icon of each button, so a theme change can draw them again in the new colours
extern std::map<fld::FlatButton *, std::pair<std::string, std::string>> g_icons;

inline Fl_Color icon_ink(fld::FlatButton *b) { return b->labelcolor(); }

inline void set_icon(fld::FlatButton *b, const char *icon, const char *fallback) {
  g_icons[b] = {icon, fallback};
  // single-colour icons in the button's text colour, so they read on the bar
  // in the light and the dark theme alike
  if (Fl_Image *img = fld::ui_icon(icon, 20, icon_ink(b))) {
    b->icon_image(img);
    b->label(nullptr);
  } else {
    b->icon_image(nullptr);
    b->label(fallback);
  }
}

// The play button: a round accent button, the largest of the bar
class PlayButton : public fld::FlatButton {
public:
  using fld::FlatButton::FlatButton;
  int handle(int e) override {
    if (e == FL_ENTER || e == FL_LEAVE) {
      hover_ = e == FL_ENTER;
      redraw();
    }
    return fld::FlatButton::handle(e);
  }
protected:
  void draw() override {
    const fld::Palette &p = fld::palette();
    fl_color(color());
    fl_rectf(x(), y(), w(), h());
    int d = std::min(w(), h()) - 2;
    int cx = x() + (w() - d) / 2, cy = y() + (h() - d) / 2;
    Fl_Color c = p.accent;
    if (!active_r()) c = fl_color_average(c, color(), 0.45f);
    else if (value() || Fl::pushed() == this) c = fl_color_average(c, FL_BLACK, 0.8f);
    else if (hover_) c = fl_color_average(c, FL_WHITE, 0.85f);
    fl_color(c);
    fl_pie(cx, cy, d, d, 0, 360);
    if (Fl_Image *img = image_) img->draw(x() + (w() - img->w()) / 2, y() + (h() - img->h()) / 2);
    else if (label()) {
      fl_color(p.accent_fg);
      fl_font(labelfont(), labelsize());
      fl_draw(label(), x(), y(), w(), h(), FL_ALIGN_CENTER, nullptr, 0);
    }
  }
public:
  Fl_Image *image_ = nullptr;
private:
  bool hover_ = false;
};
extern PlayButton *g_play_btn;

// defined in one unit, used in another
void save_settings();
void set_icon(fld::FlatButton *b, const char *icon, const char *fallback);
void open_files(const std::vector<std::string> &files, bool append);
void open_dialog(bool append);
void open_url();
void add_subtitles();
void update_time();
void update_volume();
void update_play_button();
void update_title();
void toggle_pause();
void change_volume(double d);
void seek(double secs);
void set_speed(double s);
void layout();
void toggle_fullscreen();
void quit();
void fill_playlist();
void update_order_buttons();
void set_shuffle(bool on);
void set_repeat(media::Repeat r);
void toggle_playlist();
void save_playlist();
void playlist_menu(int mx, int my);
void update_mpris();
void take_screenshot();
void toggle_loop();
void toggle_mute();
void show_menu(int mx, int my);
void set_theme(const std::string &t);
// player_playlist.cpp: the playlist (double click plays, Delete removes, drops add)
Fl_Hold_Browser *make_playlist_browser(int X, int Y, int W, int H);
