// fl-panel: the volume button and popup (PipeWire, wpctl or pactl; MPRIS)
//
// A borderless FLTK window with app_id "fldesktop.panel"; fl-wm pins it to the
// bottom (or top) edge of the primary output and reserves its height. The
// task list comes from the wlr-foreign-toplevel-management protocol.
#include "fld/i18n.h"
#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Menu_Item.H>
#include <FL/Fl_Slider.H>
#include <FL/fl_ask.H>
#include <FL/fl_draw.H>
#include <FL/platform.H>

#include <wayland-client.h>
#include "wlr-foreign-toplevel-management-unstable-v1-client-protocol.h"

#include <algorithm>
#include <cmath>
#include <csignal>
#include <cstring>
#include <ctime>
#include <langinfo.h>
#include <locale.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "fld/config_watch.h"
#include "fld/menus.h"
#include "fld/session.h"
#include "fld/desktop_entry.h"
#include "fld/icons.h"
#include "fld/ini.h"
#include "fld/layer_shell.h"
#include "fld/theme.h"
#include "fld/util.h"
#include "fld/widgets.h"
#include "applet_loader.h"
#include "panel.h"
#include "panel_app.h"

// Volume via wpctl (PipeWire) or pactl (PulseAudio) ---------------------------

static bool have_wpctl() { static int v = -1; if (v < 0) v = !fld::which("wpctl").empty(); return v; }
static bool have_pactl() { static int v = -1; if (v < 0) v = !fld::which("pactl").empty(); return v; }

#ifdef FLD_HAVE_MPRIS
#include "mpris.h"
#endif
#ifdef FLD_HAVE_AUDIO
#include "audiobackend.h"
AudioBackend *g_audio = nullptr;


// What the panel itself just set. PipeWire reports a change a little later,
// and the reports in between (the route of a sound card and its node are
// separate objects) still carry the old level or mute: for a moment the
// panel keeps its own values, so the next key press steps from the level it
// set and Mute toggles what is really there.
static struct {
  int pct = -1, muted = -1;
  double until = 0;
} g_vol_pending;
static double mono_now() {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9;
}
static void vol_pending(int pct, int muted) {
  if (pct >= 0) g_vol_pending.pct = pct;
  if (muted >= 0) g_vol_pending.muted = muted;
  g_vol_pending.until = mono_now() + 0.6;
}

void audio_changed() {
  const Audio::Device *d = g_audio->defaultDevice(Audio::Sink);
  bool was_visible = P.volume->visible();
  if (d && g_audio->isConnected()) {
    int pct = (int)lround(Audio::level(d->volumes) * 100);
    bool muted = d->muted;
    if (mono_now() < g_vol_pending.until) {
      // a report that agrees ends the wait; an older one is ignored
      if (g_vol_pending.pct >= 0) {
        if (pct == g_vol_pending.pct) g_vol_pending.pct = -1;
        else pct = g_vol_pending.pct;
      }
      if (g_vol_pending.muted >= 0) {
        if ((int)muted == g_vol_pending.muted) g_vol_pending.muted = -1;
        else muted = g_vol_pending.muted;
      }
    } else {
      g_vol_pending.pct = g_vol_pending.muted = -1;
    }
    P.volume_pct = pct;
    P.muted = muted;
  } else {
    P.volume_pct = -1;
  }
  update_volume_widget();
  if (was_visible != (bool)P.volume->visible()) relayout();
  // the programs recording from a microphone (not from a monitor of the output)
  std::vector<std::string> rec;
  for (const Audio::Stream *s : g_audio->streams(Audio::Recording)) {
    if (s->corked) continue;
    const Audio::Device *dev = g_audio->device(s->deviceId);
    if (dev && dev->isMonitor) continue;
    std::string n = !s->appName.empty() ? s->appName : s->binary;
    if (!n.empty() && std::find(rec.begin(), rec.end(), n) == rec.end()) rec.push_back(n);
  }
  privacy_audio(rec);
  privacy_video(g_audio->model().videoUsers, g_audio->model().videoRunning);
}
#endif

static const char *volume_icon(int pct, bool muted) {
  return muted || pct == 0 ? "audio-volume-muted"
         : pct < 34        ? "audio-volume-low"
         : pct < 67        ? "audio-volume-medium"
                           : "audio-volume-high";
}

void query_volume() {
#ifdef FLD_HAVE_AUDIO
  if (g_audio) return; // updates arrive from the PipeWire backend
#endif
  std::string out;
  P.volume_pct = -1;
  if (have_wpctl() && fld::run_capture({"wpctl", "get-volume", "@DEFAULT_AUDIO_SINK@"}, out) == 0) {
    // "Volume: 0.45 [MUTED]"
    double v = 0;
    if (sscanf(out.c_str(), "Volume: %lf", &v) == 1) P.volume_pct = (int)lround(v * 100);
    P.muted = out.find("MUTED") != std::string::npos;
  } else if (have_pactl() && fld::run_capture({"pactl", "get-sink-volume", "@DEFAULT_SINK@"}, out) == 0) {
    size_t p = out.find('%');
    if (p != std::string::npos) {
      size_t s = out.rfind(' ', p);
      P.volume_pct = atoi(out.substr(s + 1, p - s - 1).c_str());
    }
    std::string m;
    fld::run_capture({"pactl", "get-sink-mute", "@DEFAULT_SINK@"}, m);
    P.muted = m.find("yes") != std::string::npos;
  }
}

void update_volume_widget() {
  if (P.volume_pct < 0) {
    P.volume->hide();
    return;
  }
  P.volume->show();
  panel_icon(P.volume, volume_icon(P.volume_pct, P.muted), "audio-speakers");
  char tip[64];
  snprintf(tip, sizeof tip, P.muted ? _("Volume %d%% (muted)") : _("Volume %d%%"), P.volume_pct);
  P.volume->copy_tooltip(tip);
  P.volume->redraw();
}

static void set_volume(int pct) {
  pct = std::max(0, std::min(150, pct));
#ifdef FLD_HAVE_AUDIO
  if (g_audio) {
    if (const Audio::Device *d = g_audio->defaultDevice(Audio::Sink)) {
      g_audio->setDeviceLevel(d->id, pct / 100.0f);
      vol_pending(pct, -1);
    }
    P.volume_pct = pct;
    update_volume_widget();
    return;
  }
#endif
  char v[16];
  std::string out;
  if (have_wpctl()) {
    snprintf(v, sizeof v, "%d%%", pct);
    fld::run_capture({"wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", v}, out);
  } else if (have_pactl()) {
    snprintf(v, sizeof v, "%d%%", pct);
    fld::run_capture({"pactl", "set-sink-volume", "@DEFAULT_SINK@", v}, out);
  }
  P.volume_pct = pct;
  update_volume_widget();
}

static void toggle_mute() {
#ifdef FLD_HAVE_AUDIO
  if (g_audio) {
    // set what the panel shows the opposite of, not what the last report said
    if (const Audio::Device *d = g_audio->defaultDevice(Audio::Sink)) {
      bool muted = !P.muted;
      g_audio->setDeviceMute(d->id, muted);
      vol_pending(-1, muted);
      P.muted = muted;
      update_volume_widget();
    }
    return;
  }
#endif
  std::string out;
  if (have_wpctl()) fld::run_capture({"wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "toggle"}, out);
  else if (have_pactl()) fld::run_capture({"pactl", "set-sink-mute", "@DEFAULT_SINK@", "toggle"}, out);
  P.muted = !P.muted;
  update_volume_widget();
}

static std::string sink_name() {
#ifdef FLD_HAVE_AUDIO
  if (g_audio)
    if (const Audio::Device *d = g_audio->defaultDevice(Audio::Sink)) return d->description;
#endif
  return "";
}

int panel_volume_pct() {
  if (P.volume_pct < 0) query_volume();
  return P.volume_pct;
}

bool panel_volume_muted() { return P.muted; }

void panel_volume_set(int pct) {
  if (P.muted) toggle_mute();
  set_volume(std::clamp(pct, 0, 150));
}

void panel_volume_step(int delta) {
  if (P.volume_pct < 0) query_volume();
  if (P.volume_pct < 0) return;
  // the keys stop at 100 %; above that only the mixer goes
  int pct = P.volume_pct;
  if (delta > 0) pct = pct >= 100 ? pct : std::min(100, pct + delta);
  else pct = std::max(0, pct + delta);
  if (P.muted && delta > 0) toggle_mute(); // turning it up unmutes
  set_volume(pct);
  osd_show(volume_icon(pct, false), pct, sink_name());
}

void panel_volume_toggle_mute() {
  bool muted = !P.muted;
  toggle_mute();
  // muted: the level that comes back on unmute, with "Muted" over it
  if (P.volume_pct >= 0) osd_show(volume_icon(P.volume_pct, muted), P.volume_pct, muted ? std::string(_("Muted")) : sink_name());
}

void panel_mic_toggle_mute() {
  bool muted = false;
#ifdef FLD_HAVE_AUDIO
  if (g_audio) {
    const Audio::Device *d = g_audio->defaultDevice(Audio::Source);
    if (!d) return;
    muted = !d->muted;
    g_audio->toggleDefaultMute(Audio::Source);
  } else
#endif
  {
    std::string out;
    if (have_wpctl()) {
      fld::run_capture({"wpctl", "set-mute", "@DEFAULT_AUDIO_SOURCE@", "toggle"}, out);
      fld::run_capture({"wpctl", "get-volume", "@DEFAULT_AUDIO_SOURCE@"}, out);
      muted = out.find("MUTED") != std::string::npos;
    } else if (have_pactl()) {
      fld::run_capture({"pactl", "set-source-mute", "@DEFAULT_SOURCE@", "toggle"}, out);
      fld::run_capture({"pactl", "get-source-mute", "@DEFAULT_SOURCE@"}, out);
      muted = out.find("yes") != std::string::npos;
    } else {
      return;
    }
  }
  osd_show(muted ? "microphone-sensitivity-muted" : "microphone-sensitivity-high", -1,
           muted ? _("Microphone off") : _("Microphone on"));
}

class VolumeButton : public fld::FlatButton {
public:
  using fld::FlatButton::FlatButton;
  int handle(int e) override {
    if (e == FL_MOUSEWHEEL) {
      set_volume(P.volume_pct - Fl::event_dy() * 5);
      return 1;
    }
    if (e == FL_PUSH && Fl::event_button() == FL_MIDDLE_MOUSE) {
      toggle_mute();
      return 1;
    }
    return fld::FlatButton::handle(e);
  }
};

fld::FlatButton *make_volume_button(int X, int Y, int W, int H) { return new VolumeButton(X, Y, W, H); }

void volume_menu(fld::Menu &m) {
  m.toggle(_("Mute"), P.muted, [] { toggle_mute(); }).divider();
  m.item(_("Sound Settings…"), [] { fld::spawn({"fl-settings", "sound"}); });
  m.item(_("Volume Mixer…"), [] { fld::spawn({"fl-mixer"}); });
}

void volume_cb(Fl_Widget *w, void *) {
  if (panel_popup_toggle(w)) return; // open: a second click closes it
  // measured, so that larger fonts fit: the slider takes what Mute leaves
  const char *mute_l = _("Mute"), *settings_l = _("Sound Settings"), *mixer_l = _("Volume Mixer");
  const char *hint_l = _("On the icon: scroll to adjust, middle-click to mute");
  int row = std::max(26, fld::ui_font_size() + 12);
  fl_font(FL_HELVETICA, fld::ui_size(12));
  int bw = std::max(116, (int)std::max(fl_width(settings_l), fl_width(mixer_l)) + 20);
  int PW = std::max(260, 12 + 2 * bw + 4 + 12);
  fl_font(FL_HELVETICA, FL_NORMAL_SIZE);
  int mute_w = (int)fl_width(mute_l) + FL_NORMAL_SIZE + 14; // the box, a gap, the text
  fl_font(FL_HELVETICA, fld::ui_size(11));
  int hint_w = PW - 24, hint_h = 0;
  fl_measure(hint_l, hint_w, hint_h, 0);
  int media_h = 0;
#ifdef FLD_HAVE_MPRIS
  static mpris::Player player;
  const mpris::Player *ap = mpris::active(mpris::Client::get().state());
  if (ap) {
    player = *ap;
    media_h = 62;
  }
#endif
  int oy = media_h;
  int body_h = 12 + row + 4 + hint_h + 6 + row + 8;
  PanelPopup pop(PW, body_h + media_h);
#ifdef FLD_HAVE_MPRIS
  if (media_h) {
    // now playing: what, and the buttons (they act on the active player)
    static std::string what, who;
    what = fld::escape_at(player.title.empty() ? player.identity : player.title);
    who = fld::escape_at(player.title.empty() ? "" : (player.artist.empty() ? player.identity : player.artist));
    Fl_Box *t = new Fl_Box(12, 8, 140, 22, what.c_str());
    t->labelfont(FL_HELVETICA_BOLD);
    t->labelsize(13);
    t->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP);
    t->tooltip(what.c_str());
    Fl_Box *a = new Fl_Box(12, 30, 140, 20, who.c_str());
    a->labelsize(12);
    a->labelcolor(fld::palette().fg_dim);
    a->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP);
    struct Btn {
      const char *icon, *tip, *method;
      bool on;
    } btns[] = {{"media-skip-backward", _("Previous"), "Previous", player.can_prev},
                {player.status == "Playing" ? "media-playback-pause" : "media-playback-start",
                 player.status == "Playing" ? _("Pause") : _("Play"), "PlayPause", player.can_play || player.can_pause},
                {"media-skip-forward", _("Next"), "Next", player.can_next}};
    int bx = 156;
    for (auto &b : btns) {
      fld::FlatButton *fb = new fld::FlatButton(bx, 12, 30, 30);
      fb->icon_name(b.icon, 18);
      if (!fld::icon(b.icon, 18)) fb->copy_label(!strcmp(b.method, "Next") ? "⏭" : !strcmp(b.method, "Previous") ? "⏮" : "⏯");
      fb->tooltip(b.tip);
      fb->callback([](Fl_Widget *, void *m) { mpris::Client::get().command((const char *)m); }, (void *)b.method);
      if (!b.on) fb->deactivate();
      bx += 32;
    }
    Fl_Box *line = new Fl_Box(12, media_h - 6, PW - 24, 1);
    line->box(FL_FLAT_BOX);
    line->color(fld::palette().border);
  }
#endif
  int mute_x = PW - 12 - mute_w;
  Fl_Slider *s = new Fl_Slider(12, oy + 12 + (row - 22) / 2, mute_x - 8 - 12, 22);
  s->type(FL_HOR_NICE_SLIDER);
  s->bounds(0, 100);
  s->step(1);
  s->value(std::min(100, P.volume_pct));
  s->callback([](Fl_Widget *sl, void *) { set_volume((int)((Fl_Slider *)sl)->value()); });
  s->when(FL_WHEN_CHANGED);
  Fl_Check_Button *m = new fld::CheckButton(mute_x, oy + 12, mute_w, row, mute_l);
  m->value(P.muted);
  m->callback([](Fl_Widget *, void *) { toggle_mute(); });
  int hy = oy + 12 + row + 4;
  Fl_Box *more = new Fl_Box(12, hy, hint_w, hint_h);
  more->labelsize(fld::ui_size(11));
  more->labelcolor(fld::palette().fg_dim);
  more->label(hint_l);
  more->align(FL_ALIGN_LEFT | FL_ALIGN_TOP | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
  int by = hy + hint_h + 6;
  Fl_Button *settings = new Fl_Button(12, by, bw, row, settings_l);
  settings->labelsize(fld::ui_size(12));
  settings->callback([](Fl_Widget *b, void *) {
    fld::spawn({"fl-settings", "sound"});
    b->window()->hide();
  });
  Fl_Button *mixer = new Fl_Button(PW - 12 - bw, by, bw, row, mixer_l);
  mixer->labelsize(fld::ui_size(12));
  mixer->callback([](Fl_Widget *b, void *) {
    fld::spawn({"fl-mixer"});
    b->window()->hide();
  });
  pop.end();
  pop.popup_at(w, P.top);
}
