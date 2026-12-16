// fl-media-player: video and music player for fldesktop, built on GStreamer
// (fl-video before 0.1.4)
#include "fld/i18n.h"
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

#include "player_app.h"

Settings S;
VideoWindow *g_win;
Player *g_player;
fgst::FrameView *g_surface;
Fl_Group *g_bar;
fld::Slider *g_seek, *g_vol;
Fl_Box *g_time;
Fl_Button *g_total;
bool g_show_left = false;
fld::FlatButton *g_prev, *g_next, *g_mute, *g_full, *g_menu;
bool g_fullscreen = false, g_bar_visible = true, g_force_sw = false;
bool g_gl_deferred = false;
bool g_seeking = false;
Fl_Group *g_side;
Fl_Hold_Browser *g_list;
fld::FlatButton *g_shuffle_btn, *g_repeat_btn, *g_list_btn;
std::map<fld::FlatButton *, std::pair<std::string, std::string>> g_icons;
PlayButton *g_play_btn;


// ---- window ---------------------------------------------------------------------------

static void hide_bar_cb(void *) {
  if (!g_fullscreen || Fl::belowmouse() == g_bar || (Fl::belowmouse() && Fl::belowmouse()->parent() == g_bar)) {
    if (g_fullscreen) Fl::repeat_timeout(2.5, hide_bar_cb);
    return;
  }
  g_bar_visible = false;
  layout();
}

static void poke_bar() {
  if (!g_fullscreen) return;
  if (!g_bar_visible) {
    g_bar_visible = true;
    layout();
  }
  Fl::remove_timeout(hide_bar_cb);
  Fl::add_timeout(2.5, hide_bar_cb);
}

class VideoWindow : public Fl_Double_Window {
public:
  using Fl_Double_Window::Fl_Double_Window;
  void resize(int X, int Y, int W, int H) override {
    Fl_Double_Window::resize(X, Y, W, H);
    layout();
  }
  int handle(int e) override {
    switch (e) {
      case FL_DND_ENTER: case FL_DND_DRAG: case FL_DND_RELEASE: return 1;
      case FL_PASTE: {
        char cwd[4096];
        auto files = video::parse_uri_list(std::string(Fl::event_text(), Fl::event_length()),
                                           getcwd(cwd, sizeof cwd) ? cwd : "/");
        // dropping while something plays adds to the playlist
        open_files(files, g_player->has_media() && !(Fl::event_state() & FL_CTRL));
        return 1;
      }
      case FL_MOVE: case FL_ENTER:
        poke_bar();
        break;
    }
    return Fl_Double_Window::handle(e);
  }
};

void set_window_title(const std::string &t) { g_win->copy_label(t.c_str()); }

void layout() {
  int W = g_win->w(), H = g_win->h();
  bool bar = !g_fullscreen || g_bar_visible;
  int vh = bar ? H - BAR : H;
  bool side = S.playlist && !g_fullscreen && W >= SIDE + 240;
  int sw = side ? SIDE : 0;
  g_surface->widget()->resize(0, 0, std::max(1, W - sw), std::max(1, vh));
  g_side->resize(W - sw, 0, SIDE, std::max(1, vh));
  if (side) {
    g_side->show();
    // the list above a row of buttons
    int sx = W - sw, sy = 0, sh = std::max(1, vh);
    g_list->resize(sx, sy, SIDE, std::max(1, sh - 40));
    int bx = sx + 4, by = sy + sh - 38;
    for (int i = 1; i < g_side->children(); i++) {
      g_side->child(i)->resize(bx, by, 34, 34);
      bx += 36;
    }
  } else {
    g_side->hide();
  }
  g_bar->resize(0, H - BAR, W, BAR);
  if (bar) g_bar->show();
  else g_bar->hide();
  // the bar's children are laid out by hand. The top row: the elapsed time,
  // the seek bar, the length
  int top = H - BAR + 6;
  int tw = 64;
  g_time->resize(10, top, tw, 22);
  g_total->resize(W - 10 - tw, top, tw, 22);
  g_seek->resize(10 + tw + 6, top + 2, std::max(40, W - 2 * (10 + tw + 6)), 18);
  // the second row: sound on the left, prev/play/next in the middle, the
  // view buttons on the right (play moves left on a narrow window)
  int y = top + 28, bh = 38;
  int right = W - 10;
  g_menu->resize(right - bh, y, bh, bh); right -= bh + 2;
  g_full->resize(right - bh, y, bh, bh); right -= bh + 2;
  g_list_btn->resize(right - bh, y, bh, bh); right -= bh;
  int x = 10;
  g_mute->resize(x, y, bh, bh); x += bh + 2;
  int cw = 3 * bh + 12 + 8; // prev, play (larger), next
  int vw = std::max(0, std::min(110, (W - cw) / 2 - x - bh * 3 - 16));
  if (vw >= 50) {
    g_vol->show();
    g_vol->resize(x, y + (bh - 18) / 2, vw, 18);
    x += vw + 8;
  } else {
    g_vol->hide();
  }
  int cx = std::max(x + 4, (W - cw) / 2);
  if (cx + cw > right) cx = std::max(x + 4, right - cw - 4);
  g_prev->resize(cx, y, bh, bh);
  g_play_btn->resize(cx + bh + 4, y - 3, bh + 6 + 6, bh + 6);
  g_next->resize(cx + bh + 4 + bh + 12 + 4, y, bh, bh);
  g_win->redraw();
}

void toggle_fullscreen() {
  g_fullscreen = !g_fullscreen;
  if (g_fullscreen) {
    g_win->fullscreen();
    g_bar_visible = false;
    Fl::remove_timeout(hide_bar_cb);
  } else {
    g_win->fullscreen_off();
    g_bar_visible = true;
  }
  set_icon(g_full, g_fullscreen ? "view-restore" : "view-fullscreen", g_fullscreen ? "⤡" : "⛶");
  layout();
}

void quit() {
  g_player->save_position();
  S.volume = g_player->volume();
  save_settings();
  idle::inhibit(g_win, false);
#ifdef FLD_HAVE_MPRIS
  mprisd::inhibit_idle(false);
#endif
  g_win->hide();
}

// ---- MPRIS ------------------------------------------------------------------------------

void update_mpris() {
#ifdef FLD_HAVE_MPRIS
  mprisd::Status s;
  if (g_player->has_media()) {
    s.playback = g_player->at_end() ? "Stopped" : g_player->paused() ? "Paused" : "Playing"; // i18n-ignore
    s.track_id = "/org/fldesktop/MediaPlayer/track/" + std::to_string(g_player->current());
    s.title = g_player->track_title().empty() ? g_player->title() : g_player->track_title();
    s.artist = g_player->artist();
    s.album = g_player->album();
    if (!g_player->cover_path().empty()) s.art_url = "file://" + g_player->cover_path();
    const auto &it = g_player->playlist()[(size_t)g_player->current()];
    s.url = video::is_url(it.location) ? it.location : video::to_uri(it.location);
    s.length = g_player->duration();
    s.position = std::max(0.0, g_player->position());
    s.can_seek = g_player->seekable();
  }
  s.volume = g_player->muted() ? 0 : g_player->volume() / 100.0;
  s.rate = g_player->rate();
  s.can_next = g_player->has_next();
  s.can_prev = g_player->has_prev();
  s.shuffle = g_player->shuffle();
  s.loop = g_player->repeat() == media::Repeat::One ? "Track" : g_player->repeat() == media::Repeat::All ? "Playlist" : "None"; // i18n-ignore
  mprisd::update(s);
#endif
}

static void start_mpris() {
#ifdef FLD_HAVE_MPRIS
  mprisd::Handlers h;
  h.command = [](const std::string &m) {
    if (m == "PlayPause") toggle_pause();
    else if (m == "Play") { if (g_player->paused() || g_player->at_end()) toggle_pause(); }
    else if (m == "Pause") { if (!g_player->paused()) g_player->pause(); }
    else if (m == "Stop") { g_player->pause(); g_player->seek(0, false); }
    else if (m == "Next") g_player->next();
    else if (m == "Previous") g_player->prev();
  };
  h.seek = [](double d) {
    g_player->seek_relative(d);
    mprisd::seeked(g_player->position());
  };
  h.set_position = [](double p) {
    g_player->seek(p, true);
    mprisd::seeked(p);
  };
  h.open = [](const std::string &uri) {
    char cwd[4096];
    open_files(video::parse_uri_list(uri, getcwd(cwd, sizeof cwd) ? cwd : "/"), false);
  };
  h.set_volume = [](double v) {
    S.volume = v * 100;
    g_player->set_volume(S.volume);
    g_player->set_mute(false);
    update_volume();
    update_mpris();
  };
  h.set_shuffle = [](bool b) { set_shuffle(b); };
  h.set_loop = [](const std::string &l) {
    set_repeat(l == "Track" ? media::Repeat::One : l == "Playlist" ? media::Repeat::All : media::Repeat::Off);
  };
  h.raise = [] { g_win->show(); };
  h.quit = [] { quit(); };
  mprisd::start(h);
#endif
}

// ---- keys and mouse ---------------------------------------------------------------------

static int global_keys(int e) {
  if (getenv("FLD_VIDEO_DEBUG") && (e == FL_SHORTCUT || e == FL_KEYBOARD))
    fprintf(stderr, "fl-media-player: key event %d key %d focus %p\n", e, Fl::event_key(), (void *)Fl::focus());
  if (e != FL_SHORTCUT) return 0;
  // let text fields in dialogs have their keys
  if (Fl::focus() && Fl::focus()->top_window() != g_win) return 0;
  int k = Fl::event_key(), st = Fl::event_state();
  bool ctrl = st & FL_CTRL, shift = st & FL_SHIFT;
  poke_bar();
  if (ctrl) {
    switch (k) {
      case 'o': open_dialog(false); return 1;
      case 'u': open_url(); return 1;
      case 'q': quit(); return 1;
      case 'r': toggle_loop(); return 1;
    }
    return 0;
  }
  switch (k) {
    case ' ': case 'k': case FL_Pause: toggle_pause(); return 1;
    case FL_Left: seek(shift ? -60 : -5); return 1;
    case FL_Right: seek(shift ? 60 : 5); return 1;
    case FL_Up: change_volume(5); return 1;
    case FL_Down: change_volume(-5); return 1;
    case 'f': case FL_F + 11: toggle_fullscreen(); return 1;
    case FL_Escape: if (g_fullscreen) { toggle_fullscreen(); return 1; } return 1; // never close on Esc
    case 'm': toggle_mute(); return 1;
    case '[': set_speed(video::next_speed(g_player->rate(), -1)); return 1;
    case ']': set_speed(video::next_speed(g_player->rate(), 1)); return 1;
    case FL_BackSpace: set_speed(1); return 1;
    case 's': take_screenshot(); return 1;
    case 'n': case FL_Page_Down: g_player->next(); return 1;
    case 'p': case FL_Page_Up: g_player->prev(); return 1;
    case 'v':
      g_player->set_subtitles_visible(!g_player->subtitles_visible());
      g_surface->show_message(g_player->subtitles_visible() ? _("Subtitles: on") : _("Subtitles: off"));
      return 1;
    case 'j': g_player->cycle_track("sub"); return 1;
    case '#': g_player->cycle_track("audio"); return 1;
    case '.': g_player->frame_step(1); return 1;
    case ',': g_player->frame_step(-1); return 1;
    case 'i': g_surface->show_message(g_player->info(), 4); return 1;
    case 'l': toggle_playlist(); return 1;
    case FL_Menu: show_menu(g_win->w() / 2, g_win->h() / 2); return 1;
  }
  return 0;
}

static int surface_event(int e) {
  switch (e) {
    case FL_PUSH:
      if (Fl::event_button() == FL_RIGHT_MOUSE) {
        show_menu(Fl::event_x(), Fl::event_y());
        return 1;
      }
      if (Fl::event_button() == FL_LEFT_MOUSE && !g_player->has_media()) {
        open_dialog(false); // the empty player says "click"
        return 1;
      }
      if (Fl::event_button() == FL_LEFT_MOUSE) {
        if (Fl::event_clicks()) toggle_fullscreen();
        toggle_pause(); // the second click of a double click undoes the first
        return 1;
      }
      return 1;
    case FL_MOUSEWHEEL:
      change_volume(-Fl::event_dy() * 5.0);
      return 1;
    case FL_MOVE: case FL_ENTER:
      poke_bar();
      return 1;
  }
  return 0;
}

// ---- main ---------------------------------------------------------------------------------

static void replace_surface();

static void make_surface(int W, int H) {
  g_win->begin();
  g_surface = fgst::FrameView::create(0, 0, W, H - BAR, g_force_sw || g_gl_deferred);
  g_win->end();
  g_surface->set_slot(&g_player->frames());
  g_surface->on_event = surface_event;
  // software rendering: let the pipeline scale to the widget size
  g_surface->on_resize = [](int w, int h) {
    if (g_surface && g_surface->software()) g_player->set_scale_to(w, h);
  };
  if (g_surface->software()) g_player->set_scale_to(W, H - BAR);
  else g_player->set_scale_to(0, 0);
  g_surface->on_failed = [] {
    // no usable OpenGL: switch to the software renderer
    g_force_sw = true;
    replace_surface();
  };
}

static void replace_surface() {
  fgst::FrameView *old = g_surface;
  g_win->remove(old->widget());
  Fl::delete_widget(old->widget());
  make_surface(g_win->w(), g_win->h());
  g_win->insert(*g_surface->widget(), 0);
  g_surface->widget()->show();
  g_surface->start();
  layout();
  update_play_button();
}

// the first video: now the OpenGL surface
static void video_needs_gl() {
  if (!g_gl_deferred || !g_player->has_video()) return;
  g_gl_deferred = false;
  if (!g_force_sw) replace_surface();
}

// Colours from the palette (the desktop's theme or the player's own choice):
// at the start and whenever the theme changes
void restyle() {
  const fld::Palette &p = fld::palette();
  Fl_Color bg = p.bg, fg = p.fg;
  g_bar->color(bg);
  for (int i = 0; i < g_bar->children(); i++) {
    Fl_Widget *c = g_bar->child(i);
    c->color(bg);
    c->labelcolor(fg);
  }
  g_time->labelcolor(fg);
  g_total->labelcolor(p.fg_dim);
  for (fld::Slider *sl : {g_seek, g_vol}) {
    sl->color(bg);
    sl->selection_color(p.accent);
    sl->track_color(fl_color_average(fg, bg, p.dark ? 0.25f : 0.2f));
    sl->knob_color(p.dark ? FL_WHITE : p.accent);
  }
  g_side->color(p.bg2);
  g_list->color(p.bg2);
  g_list->textcolor(p.fg);
  g_list->selection_color(p.selection);
  for (int i = 1; i < g_side->children(); i++) {
    g_side->child(i)->color(p.bg2);
    g_side->child(i)->labelcolor(p.fg);
  }
  for (auto &it : g_icons) set_icon(it.first, it.second.first.c_str(), it.second.second.c_str());
  set_icon(g_prev, "media-skip-backward", "⏮");
  set_icon(g_next, "media-skip-forward", "⏭");
  set_icon(g_list_btn, "view-list", "☰");
  set_icon(g_full, g_fullscreen ? "view-restore" : "view-fullscreen", g_fullscreen ? "⤡" : "⛶");
  if (fld::ui_icon("open-menu", 20, fg) || !fld::ui_icon("preferences-system", 20, fg)) set_icon(g_menu, "open-menu", "☰");
  else set_icon(g_menu, "preferences-system", "☰");
  if (g_player) {
    update_volume();
    update_play_button();
  }
  g_win->redraw();
}

// The player's theme: "auto" follows the desktop (and its changes)
static std::unique_ptr<fld::ConfigWatcher> g_desktop_watch;

static void apply_theme() {
  fld::set_theme_override(S.theme);
  fld::reload_palette();
  restyle();
}

void set_theme(const std::string &t) {
  S.theme = t;
  save_settings();
  apply_theme();
}

static void watch_desktop_theme() {
  g_desktop_watch = std::make_unique<fld::ConfigWatcher>(fld::desktop_config_path(), [] {
    if (S.theme == "auto") apply_theme();
  });
}

int main(int argc, char **argv) {
  // run once after an install or update (the autostart entry): GStreamer
  // builds its plugin registry, which made the first start take 5 s
  if (argc == 2 && !strcmp(argv[1], "--warm-registry")) {
    // the login warm-up: skipped on small machines, where it would compete
    // with whatever is opened first
    unsigned long long ram = fld::total_ram_bytes();
    if (ram && ram < (2ull << 30)) return 0;
    fgst::init();
    return 0;
  }
  load_settings();
  fld::set_theme_override(S.theme);
  fld::init_app("fl-media-player", argc, argv);
  Fl::lock(); // Fl::awake from GStreamer threads
  std::vector<std::string> files;
  char cwd[4096];
  std::string here = getcwd(cwd, sizeof cwd) ? cwd : "/";
  bool start_fs = false;
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "-h" || a == "--help") {
      printf("Usage: fl-media-player [--fullscreen] [--software] [FILE|URL|PLAYLIST...]\n");
      return 0;
    }
    if (a == "--fullscreen" || a == "-f") { start_fs = true; continue; }
    if (a == "--software") { g_force_sw = true; continue; }
    if (a == "--") {
      for (int j = i + 1; j < argc; j++) files.push_back(argv[j][0] == '/' || video::is_url(argv[j]) ? argv[j] : here + "/" + argv[j]);
      break;
    }
    if (a[0] == '-') continue;
    for (auto &f : video::parse_uri_list(a, here)) files.push_back(f);
  }
  const char *sw = getenv("FLD_VIDEO_SW");
  if (sw && *sw && strcmp(sw, "0")) g_force_sw = true;

  // GStreamer starts with the first file played (see Player::ensure_engine)
  g_player = new Player();
  g_player->set_replaygain(S.replaygain);
  g_player->set_equalizer(S.eq);
  g_player->set_resume(S.resume);
  g_player->set_volume(S.volume);
  g_player->set_shuffle(S.shuffle);
  g_player->set_repeat((media::Repeat)S.repeat);

  g_gl_deferred = !g_force_sw && files.empty();
  const fld::Palette &pal = fld::palette();
  const int W = 960, H = 600;
  g_win = new VideoWindow(W, H, _("Media Player"));
  g_win->color(FL_BLACK);
  make_surface(W, H);
  g_win->begin();
  // the playlist sidebar: the list, then its buttons
  g_side = new Fl_Group(W - SIDE, 0, SIDE, H - BAR);
  g_side->box(FL_FLAT_BOX);
  g_side->color(pal.bg2);
  g_list = make_playlist_browser(W - SIDE, 0, SIDE, H - BAR - 40);
  g_list->box(FL_FLAT_BOX);
  g_list->color(pal.bg2);
  g_list->textsize(fld::ui_size(13));
  static int list_cols[] = {SIDE - 70, 0};
  g_list->column_widths(list_cols);
  g_list->column_char('\t');
  g_list->callback([](Fl_Widget *w, void *) {
    Fl_Hold_Browser *b = (Fl_Hold_Browser *)w;
    if (Fl::event_clicks() && Fl::event() == FL_RELEASE && b->value() > 0) g_player->play_index(b->value() - 1);
  });
  auto side_btn = [&](const char *icon, const char *fallback, const char *tip, Fl_Callback *cb) {
    fld::FlatButton *b = new fld::FlatButton(0, 0, 34, 34);
    set_icon(b, icon, fallback);
    b->tooltip(tip);
    b->callback(cb);
    b->clear_visible_focus();
    return b;
  };
  side_btn("list-add", "+", _("Add files"), [](Fl_Widget *, void *) { open_dialog(true); });
  side_btn("list-remove", "−", _("Remove (Delete)"), [](Fl_Widget *, void *) {
    if (g_list->value() > 0) g_player->remove(g_list->value() - 1);
  });
  side_btn("go-up", "↑", _("Move up"), [](Fl_Widget *, void *) {
    int i = g_list->value() - 1;
    if (i > 0) {
      g_player->move(i, i - 1);
      g_list->select(i);
    }
  });
  side_btn("go-down", "↓", _("Move down"), [](Fl_Widget *, void *) {
    int i = g_list->value() - 1;
    if (i >= 0 && i + 1 < g_player->count()) {
      g_player->move(i, i + 1);
      g_list->select(i + 2);
    }
  });
  g_shuffle_btn = side_btn("media-playlist-shuffle", _("Mix"), _("Shuffle"), [](Fl_Widget *, void *) {
    set_shuffle(!g_player->shuffle());
  });
  g_shuffle_btn->type(FL_TOGGLE_BUTTON);
  g_repeat_btn = side_btn("media-playlist-repeat", _("Rep"), _("Repeat"), [](Fl_Widget *, void *) {
    set_repeat(media::next_repeat(g_player->repeat()));
  });
  g_repeat_btn->type(FL_TOGGLE_BUTTON);
  side_btn("document-save", _("Save"), _("Save the playlist"), [](Fl_Widget *, void *) { save_playlist(); });
  side_btn("open-menu", "☰", _("More"), [](Fl_Widget *w, void *) { playlist_menu(w->x(), w->y()); });
  g_side->end();
  g_side->resizable(nullptr);
  g_bar = new Fl_Group(0, H - BAR, W, BAR);
  g_bar->box(FL_FLAT_BOX);
  auto button = [&](const char *tip, Fl_Callback *cb) {
    fld::FlatButton *b = new fld::FlatButton(0, H - BAR + 5, 38, 38);
    b->labelsize(16);
    b->tooltip(tip);
    b->callback(cb);
    b->clear_visible_focus();
    return b;
  };
  g_time = new Fl_Box(0, 0, 64, 22, "--:--");
  g_time->labelsize(12);
  g_time->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT);
  g_seek = new fld::Slider(0, 0, 100, 18);
  g_seek->tooltip(_("Seek (Left/Right: 5 s, Shift: 1 min)"));
  g_seek->when(FL_WHEN_CHANGED | FL_WHEN_RELEASE);
  g_seek->clear_visible_focus();
  g_seek->wheel_step(5);
  g_seek->hover_text = [](double v) { return g_player->has_media() ? video::format_time(v) : std::string(); };
  g_seek->callback([](Fl_Widget *w, void *) {
    fld::Slider *s = (fld::Slider *)w;
    g_seeking = Fl::pushed() == s;
    // keyframe seeks while dragging, an exact one on release
    g_player->seek(s->value(), !g_seeking);
  });
  g_total = new Fl_Button(0, 0, 64, 22, "--:--");
  g_total->box(FL_FLAT_BOX);
  g_total->down_box(FL_FLAT_BOX);
  g_total->clear_visible_focus();
  g_total->labelsize(12);
  g_total->callback([](Fl_Widget *, void *) {
    g_show_left = !g_show_left;
    update_time();
  });
  g_total->align(FL_ALIGN_INSIDE | FL_ALIGN_RIGHT);
  g_total->tooltip(_("Click: the length or the time left"));
  g_mute = button(_("Mute (M)"), [](Fl_Widget *, void *) { toggle_mute(); });
  g_vol = new fld::Slider(0, 0, 100, 18);
  g_vol->range(0, 130);
  g_vol->step(1);
  g_vol->wheel_step(5);
  g_vol->value(S.volume);
  g_vol->tooltip(_("Volume (Up/Down, mouse wheel)"));
  g_vol->hover_text = [](double v) { return std::to_string((int)std::lround(v)) + "%"; };
  g_vol->clear_visible_focus();
  g_vol->callback([](Fl_Widget *w, void *) {
    S.volume = ((Fl_Slider *)w)->value();
    g_player->set_volume(S.volume);
    g_player->set_mute(false);
    update_volume();
  });
  g_prev = button(_("Previous (P)"), [](Fl_Widget *, void *) { g_player->prev(); });
  g_play_btn = new PlayButton(0, 0, 50, 44);
  g_play_btn->tooltip(_("Play (Space)"));
  g_play_btn->labelsize(18);
  g_play_btn->callback([](Fl_Widget *, void *) { toggle_pause(); });
  g_play_btn->clear_visible_focus();
  g_next = button(_("Next (N)"), [](Fl_Widget *, void *) { g_player->next(); });
  g_list_btn = button(_("Playlist (L)"), [](Fl_Widget *, void *) { toggle_playlist(); });
  g_list_btn->type(FL_TOGGLE_BUTTON);
  g_list_btn->value(S.playlist);
  g_full = button(_("Full screen (F, double-click)"), [](Fl_Widget *, void *) { toggle_fullscreen(); });
  g_menu = button(_("Menu (right-click)"), [](Fl_Widget *w, void *) { show_menu(w->x(), w->y()); });
  g_bar->end();
  restyle();
  g_win->end();
  g_win->resizable(g_win); // layout() places everything
  g_win->size_range(360, 240);
  fld::remember_window_size(g_win, "fl-media-player");
  g_win->callback([](Fl_Widget *, void *) {
    if (Fl::event() == FL_SHORTCUT && Fl::event_key() == FL_Escape) return;
    quit();
  });
  fld::set_window_icon(g_win, "fl-media-player");
  Fl::add_handler(global_keys);

  g_player->frames().on_frame = [] { g_surface->redraw(); };
  g_player->on_position = [] { update_time(); };
  g_player->on_state = [] {
    update_play_button();
    update_time();
    update_mpris();
  };
  g_player->on_playlist = [] { fill_playlist(); update_title(); };
  g_player->on_tags = [] {
    fill_playlist();
    update_play_button();
    update_mpris();
  };
  g_player->on_media = [] {
    video_needs_gl();
    update_title();
    update_time();
    update_play_button();
  };
  g_player->on_tracks = [] {
    video_needs_gl();
    update_play_button();
  };
  g_player->on_buffering = [](int pct) {
    if (pct < 100) g_surface->show_message(fld::format(_("Buffering %s%%"), {std::to_string(pct)}), 1);
  };
  g_player->on_error = [](const std::string &msg) {
    std::string m = fld::format(_("Cannot play this: %s"), {msg});
    g_surface->show_message(m, 6);
    g_win->copy_label(m.c_str());
    update_play_button();
  };

  layout();
  watch_desktop_theme();
  update_volume();
  update_play_button();
  update_title();
  update_order_buttons();
  start_mpris();
  // our yt-dlp and QuickJS-ng: fetched once a day, quietly
  if (webhelpers::update_due()) webhelpers::update([](bool, bool, const std::string &msg) {
    if (!msg.empty()) fprintf(stderr, "fl-media-player: web video helpers: %s\n", msg.c_str());
  });
  g_win->show();
  g_surface->start();
  if (start_fs) toggle_fullscreen();
  if (!files.empty()) open_files(files, false);
  int r = Fl::run();
  delete g_player;
  return r;
}
