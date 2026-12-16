// fl-media-player: opening files and URLs, the transport controls
#include "fld/i18n.h"
#include "player_app.h"


// ---- open ---------------------------------------------------------------------------

void open_files(const std::vector<std::string> &files, bool append) {
  bool first = true;
  for (auto &f : files) {
    if (video::is_subtitle(f) && g_player->has_media()) {
      g_player->add_subtitle(f);
      continue;
    }
    g_player->load(f, append || !first);
    first = false;
  }
}

static const char *kMediaFilter =
    "Media Files (*.{mp4,m4v,mkv,webm,avi,mov,wmv,flv,ogv,mpg,mpeg,ts,m2ts,3gp,mp3,ogg,oga,opus,flac,wav,m4a,aac,"
    "wma,mka,m3u,m3u8,pls})\tVideo (*.{mp4,m4v,mkv,webm,avi,mov,wmv,flv,ogv,mpg,mpeg,ts,m2ts,3gp})\t"
    "Audio (*.{mp3,ogg,oga,opus,flac,wav,m4a,aac,wma,mka})\tAll Files (*)";

static std::string g_last_dir;

void open_dialog(bool append) {
  std::string dir = g_last_dir.empty() ? fld::user_dir("VIDEOS") : g_last_dir;
  if (g_last_dir.empty() && S.playlist && fld::is_dir(fld::user_dir("MUSIC"))) dir = fld::user_dir("MUSIC");
  if (dir.empty() || !fld::is_dir(dir)) dir = fld::home_dir();
  Fl_File_Chooser fc(dir.c_str(), kMediaFilter, Fl_File_Chooser::MULTI, append ? "Add to Playlist" : "Open Media");
  fc.show();
  while (fc.shown()) Fl::wait();
  std::vector<std::string> files;
  for (int i = 1; i <= fc.count(); i++)
    if (fc.value(i)) files.push_back(fc.value(i));
  if (!files.empty()) g_last_dir = fld::dirname(files[0]);
  open_files(files, append);
}

void open_url() {
  const char *u = fl_input("%s", _("Open a network stream or web address:"), "");
  if (u && *u) open_files({fld::trim(u)}, false);
}

void add_subtitles() {
  std::string dir = g_last_dir.empty() ? fld::home_dir() : g_last_dir;
  const char *f = fl_file_chooser(_("Load Subtitles"), _("Subtitles (*.{srt,ass,ssa,vtt,sub})\tAll Files (*)"),
                                  dir.c_str(), 0);
  if (f) g_player->add_subtitle(f);
}

// ---- controls ---------------------------------------------------------------------------

void update_time() {
  double pos = g_player->has_media() ? g_player->position() : -1, dur = g_player->has_media() ? g_player->duration() : -1;
  g_time->copy_label(video::format_time(pos).c_str());
  std::string total = g_show_left && dur > 0 && pos >= 0 ? "−" + video::format_time(std::max(0.0, dur - pos))
                                                         : video::format_time(dur);
  g_total->copy_label(total.c_str());
  if (!g_seeking) {
    g_seek->range(0, dur > 0 ? dur : 1);
    g_seek->value(pos > 0 ? pos : 0);
    g_seek->redraw();
  }
  if (dur > 0 && g_player->seekable()) g_seek->activate();
  else g_seek->deactivate();
}

void update_volume() {
  bool muted = g_player->muted();
  double v = g_player->volume();
  set_icon(g_mute, muted || v <= 0 ? "audio-volume-muted" : v < 40 ? "audio-volume-low" : v < 80 ? "audio-volume-medium" : "audio-volume-high",
           muted ? _("Muted") : _("Vol"));
  if (Fl::pushed() != g_vol) g_vol->value(v);
  g_mute->tooltip(muted ? _("Unmute (M)") : _("Mute (M)"));
}

void update_play_button() {
  bool paused = g_player->paused() || g_player->at_end();
  const char *pi = paused ? "media-playback-start" : "media-playback-pause";
  g_play_btn->image_ = fld::ui_icon(pi, 22, fld::palette().accent_fg);
  g_play_btn->copy_label(g_play_btn->image_ ? nullptr : paused ? "▶" : "⏸");
  g_play_btn->tooltip(paused ? _("Play (Space)") : _("Pause (Space)"));
  g_play_btn->redraw();
  bool playing = !paused && g_player->has_media();
  idle::inhibit(g_win ? (Fl_Window *)g_win : nullptr, playing && g_player->has_video());
#ifdef FLD_HAVE_MPRIS
  // music: no automatic suspend while it plays (the screen may blank)
  mprisd::inhibit_idle(playing && !g_player->has_video());
#endif
  // audio only: a placeholder with the title instead of a black picture;
  // nothing opened yet: how to open something
  std::string ph = g_player->has_media() && !g_player->has_video() ? g_player->title() : "";
  const char *icon = "audio-x-generic";
  if (!g_player->has_media()) {
    ph = _("Open a file or drop one here\n(click, or Ctrl+O)");
    icon = "video-x-generic";
  }
  if (ph != g_surface->osd().placeholder || icon != g_surface->osd().placeholder_icon) {
    g_surface->osd().placeholder = ph;
    g_surface->osd().placeholder_icon = icon;
    g_surface->redraw();
  }
}

void update_title() {
  std::string t = g_player->title();
  long n = g_player->count(), i = g_player->current();
  if (n > 1 && i >= 0) t += " (" + std::to_string(i + 1) + "/" + std::to_string(n) + ")";
  t = t.empty() ? std::string(_("Media Player")) : fld::format(_("%s – Media Player"), {t});
  extern void set_window_title(const std::string &);
  set_window_title(t);
  if (n > 1) { g_prev->activate(); g_next->activate(); }
  else { g_prev->deactivate(); g_next->deactivate(); }
  fill_playlist();
  update_mpris();
}

void toggle_pause() {
  if (!g_player->has_media()) {
    open_dialog(false);
    return;
  }
  g_player->toggle_pause();
}

void change_volume(double d) {
  S.volume = std::max(0.0, std::min(130.0, g_player->volume() + d));
  g_player->set_volume(S.volume);
  g_player->set_mute(false);
  update_volume();
  g_surface->show_message(fld::format(_("Volume: %s%%"), {std::to_string((int)std::lround(S.volume))}));
}

void seek(double secs) {
  g_player->seek_relative(secs);
}

void set_speed(double s) {
  g_player->set_rate(s);
  char b[48];
  snprintf(b, sizeof b, _("Speed: %g×"), s);
  g_surface->show_message(b);
}
