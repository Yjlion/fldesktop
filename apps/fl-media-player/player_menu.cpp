// fl-media-player: the menu, the equalizer and the web videos dialogs
#include "fld/i18n.h"
#include "player_app.h"


// ---- menu -------------------------------------------------------------------------------

static std::vector<std::string> g_labels;
static std::vector<Player::Track> g_tracks;

static std::string esc(const std::string &t) {
  std::string e;
  for (char c : t) {
    if (c == '/' || c == '\\' || c == '&' || c == '_' || c == '@') e += '\\';
    e += c;
  }
  return e;
}

static std::string track_label(const Player::Track &t) {
  std::string l = fld::format(_("Track %s"), {std::to_string(t.index + 1)});
  if (!t.title.empty()) l += ": " + t.title;
  if (!t.lang.empty()) l += " [" + t.lang + "]";
  if (!t.codec.empty() && t.title.empty()) l += " (" + t.codec + ")";
  return l;
}

void take_screenshot() {
  std::string dir = fld::user_dir("PICTURES");
  if (dir.empty() || !fld::is_dir(dir)) dir = fld::home_dir();
  std::string saved, err;
  if (g_player->screenshot(dir, saved, err)) g_surface->show_message(fld::format(_("Screenshot: %s"), {fld::basename(saved)}), 3);
  else g_surface->show_message(fld::format(_("No screenshot: %s"), {err}), 3);
}

void toggle_loop() {
  // off, all, one
  set_repeat(media::next_repeat(g_player->repeat()));
  static const char *names[] = {N_("Repeat: off"), N_("Repeat: the playlist"), N_("Repeat: this item")};
  g_surface->show_message(_(names[(int)g_player->repeat()]));
}

void toggle_mute() {
  g_player->set_mute(!g_player->muted());
  update_volume();
}

enum { M_OPEN = 1, M_ADD, M_URL, M_SUBS, M_SHOT, M_FULL, M_RESUME, M_LOOP, M_ABOUT, M_QUIT, M_SUB_OFF, M_WEB,
       M_SIDEBAR, M_SHUFFLE, M_SAVE_LIST, M_REPEAT_OFF, M_REPEAT_ALL, M_REPEAT_ONE, M_REPLAYGAIN, M_EQUALIZER,
       M_THEME_AUTO, M_THEME_LIGHT, M_THEME_DARK,
       M_TRACK = 1000, M_SPEED = 2000, M_PLAYLIST = 3000, M_CHAPTER = 4000 };

// the equalizer: ten sliders and a few presets; changes are heard at once
static void equalizer_dialog() {
  static const char *bands[] = {"31", "62", "125", "250", "500", "1k", "2k", "4k", "8k", "16k"};
  static const struct { const char *name; double g[10]; } presets[] = {
      {N_("Flat"), {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
      {N_("Bass"), {6, 5, 4, 2, 0, 0, 0, 0, 0, 0}},
      {N_("Treble"), {0, 0, 0, 0, 0, 1, 2, 4, 5, 6}},
      {N_("Voice"), {-3, -2, 0, 2, 4, 4, 3, 1, 0, -2}},
      {N_("Loudness"), {5, 4, 2, 0, -1, 0, 1, 3, 4, 5}},
  };
  Fl_Double_Window d(460, 300, _("Equalizer"));
  d.set_modal();
  static Fl_Slider *sl[10];
  for (int i = 0; i < 10; i++) {
    sl[i] = new Fl_Slider(20 + i * 42, 20, 24, 200, bands[i]);
    sl[i]->type(FL_VERT_NICE_SLIDER);
    sl[i]->bounds(12, -24); // up is louder
    sl[i]->step(0.5);
    sl[i]->value(S.eq[(size_t)i]);
    sl[i]->align(FL_ALIGN_BOTTOM);
    sl[i]->labelsize(11);
    sl[i]->callback([](Fl_Widget *, void *) {
      for (int k = 0; k < 10; k++) S.eq[(size_t)k] = sl[k]->value();
      g_player->set_equalizer(S.eq);
    });
  }
  Fl_Choice *pre = new Fl_Choice(80, 252, 140, 28, _("Preset:"));
  for (auto &p : presets) pre->add(_(p.name));
  pre->callback([](Fl_Widget *w, void *) {
    int i = ((Fl_Choice *)w)->value();
    if (i < 0) return;
    for (int k = 0; k < 10; k++) {
      S.eq[(size_t)k] = presets[i].g[k];
      sl[k]->value(S.eq[(size_t)k]);
    }
    g_player->set_equalizer(S.eq);
  });
  Fl_Button *close = new Fl_Button(350, 252, 90, 28, _("Close"));
  close->callback([](Fl_Widget *w, void *) { w->window()->hide(); });
  d.end();
  d.show();
  while (d.shown()) Fl::wait();
  save_settings();
}

// ---- web videos: our own yt-dlp and QuickJS-ng --------------------------------------------

static void web_videos_dialog() {
  Fl_Double_Window w(520, 250, _("Web Videos"));
  w.set_modal();
  Fl_Box *about = new Fl_Box(16, 12, 488, 70,
                             _("Videos of web sites (YouTube and many others) are played through yt-dlp. The "
                             "versions in distributions are usually too old, so the player keeps its own yt-dlp "
                             "and the QuickJS-ng JavaScript engine up to date, from their GitHub releases."));
  about->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT | FL_ALIGN_TOP | FL_ALIGN_WRAP);
  Fl_Check_Button *manage = new fld::CheckButton(16, 90, 488, 26, _("Keep yt-dlp and QuickJS-ng up to date (downloaded)"));
  webhelpers::State st = webhelpers::load_state();
  manage->value(st.manage);
  Fl_Box *info = new Fl_Box(16, 122, 488, 60);
  info->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT | FL_ALIGN_TOP | FL_ALIGN_WRAP);
  info->labelcolor(fld::palette().fg_dim);
  auto show_info = [info](const std::string &extra) {
    webhelpers::State s = webhelpers::load_state();
    std::string path = webhelpers::ytdlp_path();
    std::string t = path.empty() ? std::string(_("No yt-dlp yet.")) : fld::format(_("Using %s"), {path});
    if (s.manage && !s.ytdlp_version.empty())
      t += "\nyt-dlp " + s.ytdlp_version + (s.qjs_version.empty() ? "" : ", QuickJS-ng " + s.qjs_version);
    if (!extra.empty()) t += "\n" + extra;
    info->copy_label(fld::escape_at(t).c_str());
    info->redraw();
  };
  show_info(webhelpers::updating() ? _("Checking for new versions…") : "");
  Fl_Button *now = new Fl_Button(16, 204, 140, 30, _("Update Now"));
  Fl_Return_Button *close = new fld::ReturnButton(404, 204, 100, 30, _("Close"));
  w.end();
  struct Ctx {
    std::function<void(const std::string &)> show;
    Fl_Button *now;
    std::shared_ptr<bool> alive;
  };
  auto alive = std::make_shared<bool>(true);
  Ctx ctx{show_info, now, alive};
  manage->callback([](Fl_Widget *b, void *d) {
    webhelpers::State s = webhelpers::load_state();
    s.manage = ((Fl_Check_Button *)b)->value() != 0;
    webhelpers::save_state(s);
    ((Ctx *)d)->show("");
  }, &ctx);
  now->callback([](Fl_Widget *b, void *d) {
    Ctx *c = (Ctx *)d;
    b->deactivate();
    c->show(_("Checking for new versions…"));
    auto a = c->alive;
    webhelpers::update([c, a](bool ok, bool changed, const std::string &msg) {
      if (!*a) return;
      c->now->activate();
      c->show(fld::format(!ok ? _("Failed: %s") : changed ? _("Updated: %s") : _("Up to date: %s"), {msg}));
    });
  }, &ctx);
  if (webhelpers::updating()) now->deactivate();
  close->callback([](Fl_Widget *w, void *) { w->window()->hide(); });
  w.show();
  while (w.shown()) Fl::wait();
  *alive = false;
}

void show_menu(int mx, int my) {
  g_labels.clear();
  g_tracks = g_player->tracks();
  const auto &playlist = g_player->playlist();
  g_labels.reserve(g_tracks.size() + playlist.size() + 20);
  double speed = g_player->rate();
  media::Repeat rep = g_player->repeat();
  std::vector<Fl_Menu_Item> m = {
      {_("Open…"), FL_CTRL + 'o', nullptr, (void *)M_OPEN},
      {_("Add to Playlist…"), 0, nullptr, (void *)M_ADD},
      {_("Open Address…"), FL_CTRL + 'u', nullptr, (void *)M_URL, FL_MENU_DIVIDER},
  };
  auto submenu = [&](const char *title, const char *type, bool off_item) {
    m.push_back({_(title), 0, nullptr, nullptr, FL_SUBMENU});
    size_t start = m.size();
    if (off_item) {
      bool any = false;
      for (auto &t : g_tracks) any |= t.type == type && t.selected;
      m.push_back({_("Off"), 0, nullptr, (void *)M_SUB_OFF, FL_MENU_RADIO | (any ? 0 : FL_MENU_VALUE)});
    }
    for (size_t i = 0; i < g_tracks.size(); i++) {
      if (g_tracks[i].type != type) continue;
      g_labels.push_back(esc(track_label(g_tracks[i])));
      m.push_back({g_labels.back().c_str(), 0, nullptr, (void *)(long)(M_TRACK + i),
                   FL_MENU_RADIO | (g_tracks[i].selected ? FL_MENU_VALUE : 0)});
    }
    if (m.size() == start) m.push_back({_("(none)"), 0, nullptr, nullptr, FL_MENU_INACTIVE});
    if (!strcmp(type, "sub")) {
      m.back().flags |= FL_MENU_DIVIDER;
      m.push_back({_("Load Subtitles…"), 0, nullptr, (void *)M_SUBS});
    }
    m.push_back({nullptr});
  };
  submenu(N_("Video"), "video", false);
  submenu(N_("Audio"), "audio", false);
  // the audio submenu ends with the sound settings
  m.pop_back();
  m.back().flags |= FL_MENU_DIVIDER;
  m.push_back({_("Volume Levelling (ReplayGain)"), 0, nullptr, (void *)M_REPLAYGAIN,
               FL_MENU_TOGGLE | (S.replaygain ? FL_MENU_VALUE : 0)});
  m.push_back({_("Equalizer…"), 0, nullptr, (void *)M_EQUALIZER, g_player->has_equalizer() ? 0 : FL_MENU_INACTIVE});
  m.push_back({nullptr});
  const auto &chapters = g_player->chapters();
  if (!chapters.empty()) {
    m.push_back({_("Chapters"), 0, nullptr, nullptr, FL_SUBMENU});
    double pos = g_player->position();
    for (size_t i = 0; i < chapters.size() && i < 100; i++) {
      bool here = pos >= chapters[i].start && (i + 1 == chapters.size() || pos < chapters[i + 1].start);
      std::string l = video::format_time(chapters[i].start) + "  " +
                      (chapters[i].title.empty() ? fld::format(_("Chapter %s"), {std::to_string(i + 1)}) : chapters[i].title);
      g_labels.push_back(esc(l));
      m.push_back({g_labels.back().c_str(), 0, nullptr, (void *)(long)(M_CHAPTER + i),
                   FL_MENU_RADIO | (here ? FL_MENU_VALUE : 0)});
    }
    m.push_back({nullptr});
  }
  submenu(N_("Subtitles"), "sub", true);
  m.push_back({_("Speed"), 0, nullptr, nullptr, FL_SUBMENU});
  for (size_t i = 0; i < video::speeds().size(); i++) {
    char b[16];
    snprintf(b, sizeof b, "%g×", video::speeds()[i]);
    g_labels.push_back(b);
    m.push_back({g_labels.back().c_str(), 0, nullptr, (void *)(long)(M_SPEED + i),
                 FL_MENU_RADIO | (std::fabs(speed - video::speeds()[i]) < 1e-6 ? FL_MENU_VALUE : 0)});
  }
  m.push_back({nullptr});
  m.push_back({_("Playlist"), 0, nullptr, nullptr, FL_SUBMENU | FL_MENU_DIVIDER});
  for (size_t i = 0; i < playlist.size() && i < 50; i++) {
    std::string n = !playlist[i].title.empty() ? playlist[i].title
                    : video::is_url(playlist[i].location) ? playlist[i].location
                                                          : fld::basename(playlist[i].location);
    g_labels.push_back(esc(n));
    m.push_back({g_labels.back().c_str(), 0, nullptr, (void *)(long)(M_PLAYLIST + i),
                 FL_MENU_RADIO | ((int)i == g_player->current() ? FL_MENU_VALUE : 0)});
  }
  if (playlist.empty()) m.push_back({"(empty)", 0, nullptr, nullptr, FL_MENU_INACTIVE});
  else m.back().flags |= FL_MENU_DIVIDER;
  m.push_back({_("Show Playlist"), 'l', nullptr, (void *)M_SIDEBAR, FL_MENU_TOGGLE | (S.playlist ? FL_MENU_VALUE : 0)});
  m.push_back({_("Save Playlist…"), 0, nullptr, (void *)M_SAVE_LIST, playlist.empty() ? FL_MENU_INACTIVE : 0});
  m.push_back({nullptr});
  m.push_back({_("Shuffle"), 0, nullptr, (void *)M_SHUFFLE, FL_MENU_TOGGLE | (g_player->shuffle() ? FL_MENU_VALUE : 0)});
  m.push_back({_("Repeat"), 0, nullptr, nullptr, FL_SUBMENU});
  m.push_back({_("Off"), 0, nullptr, (void *)M_REPEAT_OFF, FL_MENU_RADIO | (rep == media::Repeat::Off ? FL_MENU_VALUE : 0)});
  m.push_back({_("The Playlist"), 0, nullptr, (void *)M_REPEAT_ALL, FL_MENU_RADIO | (rep == media::Repeat::All ? FL_MENU_VALUE : 0)});
  m.push_back({_("This Item"), FL_CTRL + 'r', nullptr, (void *)M_REPEAT_ONE, FL_MENU_RADIO | (rep == media::Repeat::One ? FL_MENU_VALUE : 0)});
  m.push_back({nullptr});
  m.push_back({_("Resume Where I Left Off"), 0, nullptr, (void *)M_RESUME,
               FL_MENU_TOGGLE | (S.resume ? FL_MENU_VALUE : 0) | FL_MENU_DIVIDER});
  m.push_back({_("Theme"), 0, nullptr, nullptr, FL_SUBMENU});
  m.push_back({_("Follow System"), 0, nullptr, (void *)M_THEME_AUTO, FL_MENU_RADIO | (S.theme == "auto" ? FL_MENU_VALUE : 0)});
  m.push_back({_("Light"), 0, nullptr, (void *)M_THEME_LIGHT, FL_MENU_RADIO | (S.theme == "light" ? FL_MENU_VALUE : 0)});
  m.push_back({_("Dark"), 0, nullptr, (void *)M_THEME_DARK, FL_MENU_RADIO | (S.theme == "dark" ? FL_MENU_VALUE : 0)});
  m.push_back({nullptr});
  m.push_back({_("Take Screenshot"), 's', nullptr, (void *)M_SHOT});
  m.push_back({g_fullscreen ? _("Leave Full Screen") : _("Full Screen"), 'f', nullptr, (void *)M_FULL, FL_MENU_DIVIDER});
  m.push_back({_("Web Videos…"), 0, nullptr, (void *)M_WEB, FL_MENU_DIVIDER});
  m.push_back({_("About"), 0, nullptr, (void *)M_ABOUT});
  m.push_back({_("Quit"), FL_CTRL + 'q', nullptr, (void *)M_QUIT});
  m.push_back({nullptr});
  const Fl_Menu_Item *r = m[0].popup(mx, my);
  if (!r) return;
  long id = (long)r->user_data();
  if (id >= M_CHAPTER) {
    size_t i = (size_t)(id - M_CHAPTER);
    if (i < g_player->chapters().size()) g_player->seek(g_player->chapters()[i].start, true);
  } else if (id >= M_PLAYLIST) {
    g_player->play_index((int)(id - M_PLAYLIST));
  } else if (id >= M_SPEED) {
    set_speed(video::speeds()[(size_t)(id - M_SPEED)]);
  } else if (id >= M_TRACK) {
    const Player::Track &t = g_tracks[(size_t)(id - M_TRACK)];
    g_player->select_track(t.type, t.index);
  } else {
    switch (id) {
      case M_OPEN: open_dialog(false); break;
      case M_ADD: open_dialog(true); break;
      case M_URL: open_url(); break;
      case M_SUBS: add_subtitles(); break;
      case M_SUB_OFF: g_player->subtitles_off(); break;
      case M_REPLAYGAIN:
        S.replaygain = !S.replaygain;
        g_player->set_replaygain(S.replaygain);
        save_settings();
        g_surface->show_message(S.replaygain ? _("Volume levelling: on (from the next track)")
                                             : _("Volume levelling: off (from the next track)"));
        break;
      case M_EQUALIZER: equalizer_dialog(); break;
      case M_SHOT: take_screenshot(); break;
      case M_FULL: toggle_fullscreen(); break;
      case M_LOOP: toggle_loop(); break;
      case M_SIDEBAR: toggle_playlist(); break;
      case M_SHUFFLE: set_shuffle(!g_player->shuffle()); break;
      case M_SAVE_LIST: save_playlist(); break;
      case M_REPEAT_OFF: set_repeat(media::Repeat::Off); break;
      case M_REPEAT_ALL: set_repeat(media::Repeat::All); break;
      case M_REPEAT_ONE: set_repeat(media::Repeat::One); break;
      case M_RESUME:
        S.resume = !S.resume;
        g_player->set_resume(S.resume);
        save_settings();
        break;
      case M_WEB: web_videos_dialog(); break;
      case M_THEME_AUTO: set_theme("auto"); break;
      case M_THEME_LIGHT: set_theme("light"); break;
      case M_THEME_DARK: set_theme("dark"); break;
      case M_ABOUT:
        fld::about_dialog(_("Media Player"), "fl-media-player",
                          ("A video and music player built with FLTK and GStreamer.\nRendering: " +
                           std::string(g_surface->kind()))
                              .c_str());
        break;
      case M_QUIT: quit(); break;
    }
  }
}
