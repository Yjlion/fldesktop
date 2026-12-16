// fl-panel: the fldesktop taskbar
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
#ifdef FLD_HAVE_NOTIFY
#include "fld/notify_server.h"
#endif
#ifdef FLD_HAVE_AUDIO
#include "audiobackend.h"
#endif

// ---------------------------------------------------------------------------
// Widgets

Fl_Color panel_bg() { return fld::palette().panel_bg; }
Fl_Color panel_fg() { return fld::palette().panel_fg; }
// whether the panel is light (Appearance > Panel, or the light theme)
bool panel_is_light() {
  uchar r, g, b;
  Fl::get_color(panel_bg(), r, g, b);
  return 0.2126 * r + 0.7152 * g + 0.0722 * b > 128;
}
// a step away from the panel colour: darker on a light panel, lighter on a dark one
Fl_Color panel_shade(float amount) {
  return fl_color_average(panel_bg(), panel_is_light() ? FL_BLACK : FL_WHITE, 1.0f - amount);
}
Fl_Color panel_hover() { return panel_shade(panel_is_light() ? 0.08f : 0.15f); }

Panel P;
static void launcher_cb(Fl_Widget *, void *) { fld::toggle_launcher(); }

// QuickLaunch in panel.ini; the panel restarts when it changes
static std::vector<std::string> quick_ids() {
  fld::Ini c;
  c.load(fld::fld_config_dir() + "/panel.ini");
  std::vector<std::string> r;
  for (auto &x : fld::split(c.get("Panel", "QuickLaunch", "fl-files;fl-term;fl-edit"), ';')) {
    std::string t = fld::trim(x);
    if (fld::ends_with(t, ".desktop")) t.resize(t.size() - 8);
    if (!t.empty()) r.push_back(t);
  }
  return r;
}

static void set_quick_ids(const std::vector<std::string> &ids) {
  fld::Ini c;
  std::string path = fld::fld_config_dir() + "/panel.ini";
  c.load(path);
  c.set("Panel", "QuickLaunch", fld::join(ids, ";"));
  c.save(path);
}

static void quick_menu(fld::DesktopEntry *e, fld::Menu &m) {
  std::string id = e->id;
  if (fld::ends_with(id, ".desktop")) id.resize(id.size() - 8);
  auto ids = quick_ids();
  int i = (int)(std::find(ids.begin(), ids.end(), id) - ids.begin());
  int n = (int)ids.size();
  m.item(_("Open"), [e] { e->launch(); });
  for (auto &a : e->actions) {
    std::string aid = a.id;
    m.item(fld::Menu::text(a.name), [e, aid] { e->launch_action(aid); });
  }
  m.divider();
  m.item(_("Move Left"), [i] {
    auto l = quick_ids();
    if (i > 0 && i < (int)l.size()) std::swap(l[(size_t)i], l[(size_t)i - 1]);
    set_quick_ids(l);
  }, i > 0 && i < n ? 0 : FL_MENU_INACTIVE);
  m.item(_("Move Right"), [i] {
    auto l = quick_ids();
    if (i + 1 < (int)l.size()) std::swap(l[(size_t)i], l[(size_t)i + 1]);
    set_quick_ids(l);
  }, i + 1 < n ? 0 : FL_MENU_INACTIVE);
  m.item(_("Remove from Quick Launch"), [id] {
    auto l = quick_ids();
    l.erase(std::remove(l.begin(), l.end(), id), l.end());
    set_quick_ids(l);
  });
  m.divider();
  panel_menu_items(m);
}


static void quick_cb(Fl_Widget *w, void *) {
  fld::DesktopEntry *e = (fld::DesktopEntry *)w->user_data();
  e->launch();
}

// The power popup: a card like the other panel popups, one row per action
static void power_cb(Fl_Widget *btn, void *) {
  if (panel_popup_toggle(btn)) return; // open: a second click closes it
  using fld::PowerAction;
  static const PowerAction actions[] = {PowerAction::Lock, PowerAction::LogOut, PowerAction::Suspend,
                                        PowerAction::Reboot, PowerAction::PowerOff};
  const fld::Palette &pal = fld::palette();
  const int W = 230, RH = 38, PAD = 8;
  int H = PAD + 5 * RH + 9 + RH + PAD;
  PanelPopup pop(W, H);
  static int chosen;
  chosen = -1;
  int y = PAD;
  auto row = [&](const char *icon, const char *label, int id, bool active) {
    fld::FlatButton *b = new fld::FlatButton(PAD, y, W - 2 * PAD, RH);
    b->copy_label(label);
    b->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    b->color(pal.bg2);
    b->labelcolor(pal.fg);
    if (Fl_Image *img = fld::ui_icon(icon, 20)) b->icon_image(img);
    // hovered rows in the accent, like the Apps menu's selected row
    b->hover_color(pal.accent);
    b->hover_ink(pal.accent_fg, fld::ui_icon(icon, 20, pal.accent_fg));
    b->callback([](Fl_Widget *w, void *d) {
      chosen = (int)(long)d;
      w->window()->hide();
    }, (void *)(long)id);
    if (!active) b->deactivate();
    y += RH;
    return b;
  };
  for (int i = 0; i < 5; i++) {
    row(fld::power_icon(actions[i]), fld::power_label(actions[i]), i, fld::can_power(actions[i]));
    if (actions[i] == PowerAction::LogOut || i == 4) {
      Fl_Box *line = new Fl_Box(PAD + 4, y + 4, W - 2 * PAD - 8, 1);
      line->box(FL_FLAT_BOX);
      line->color(pal.border);
      y += 9;
    }
  }
  H = y + RH + PAD;
  row("preferences-system", _("Power Settings…"), 100, true);
  pop.size(W, H);
  pop.end();
  pop.popup_at(btn, P.top);
  if (chosen == 100) fld::spawn({"fl-settings", "power"});
  else if (chosen >= 0) fld::confirm_power(actions[chosen]);
}

// True if a real keyboard is connected (a key device with auto repeat and the
// kbd handler in /proc/bus/input/devices); virtual keyboards are not counted.
static bool have_physical_keyboard() {
  std::string data;
  if (!fld::read_file("/proc/bus/input/devices", data)) return true;
  bool kbd = false, virt = false;
  unsigned long ev = 0;
  for (auto &line : fld::split(data + "\n\n", '\n', true)) {
    if (line.empty()) {
      if (kbd && (ev & 0x100000) && !virt) return true;
      kbd = virt = false;
      ev = 0;
    } else if (fld::starts_with(line, "H: Handlers=")) {
      kbd = (" " + line.substr(12) + " ").find(" kbd ") != std::string::npos;
    } else if (fld::starts_with(line, "B: EV=")) {
      ev = strtoul(line.c_str() + 6, nullptr, 16);
    } else if (fld::starts_with(line, "S: Sysfs=")) {
      virt = line.find("/virtual/") != std::string::npos;
    }
  }
  return false;
}

#ifdef FLD_HAVE_NM
#include "network_ui.h"
#include "nmclient.h"

static std::string g_net_tip;

static void network_changed() {
  const nm::State &st = nm::Client::get().state();
  if (!st.running) {
    if (P.network->visible()) { P.network->hide(); relayout(); }
    return;
  }
  const char *icon;
  if (st.primary_type == "802-11-wireless") icon = nm::signal_icon(st.primary_strength);
  else if (!st.primary_type.empty()) icon = "network-wired";
  else if (!st.networking) icon = "network-offline";
  else icon = "network-wired-disconnected";
  bool connecting = false;
  for (auto &d : st.devices) if (d.connecting) connecting = true;
  if (connecting && st.primary_type.empty()) icon = "network-wired-acquiring";
  panel_icon(P.network, icon, "fl-network");
  g_net_tip = st.primary_id.empty() ? (st.networking ? std::string(_("Not connected")) : std::string(_("Networking is off")))
                                    : fld::format(_("Connected to %s"), {st.primary_id});
  for (auto &d : st.devices)
    // the loopback device is no network connection
    if (d.connected && !d.ip4.empty() && d.iface != "lo" && d.ip4[0].compare(0, 4, "127.") != 0) {
      g_net_tip += "\n" + d.iface + ": " + d.ip4[0];
      break;
    }
  for (auto &c : st.connections)
    if (c.active && (c.type == "vpn" || c.type == "wireguard")) g_net_tip += "\nVPN: " + c.id;
  P.network->tooltip(g_net_tip.c_str());
  network_popup_refresh();
  if (!P.network->visible()) { P.network->show(); relayout(); }
  P.network->redraw();
}

#endif

// ---- applet plugins -------------------------------------------------------

static const char *plugin_config(const char *id, const char *key, const char *def) {
  static std::string v;
  fld::Ini c;
  c.load(fld::fld_config_dir() + "/panel.ini");
  v = c.get(std::string("Applet:") + id, key, def ? def : "");
  return v.c_str();
}

static void plugin_spawn(const char *const *argv) {
  std::vector<std::string> a;
  for (; argv && *argv; argv++) a.push_back(*argv);
  if (!a.empty()) fld::spawn(a);
}

static void load_plugins(const fld::Ini &cfg) {
  static fld_applet_host host;
  host.abi_version = FLD_APPLET_ABI_VERSION;
  host.height = PANEL_H - 4;
  host.bg = panel_bg();
  host.fg = panel_fg();
  host.hover = panel_hover();
  host.relayout = relayout;
  host.config = plugin_config;
  host.spawn = plugin_spawn;
  std::vector<std::string> disabled;
  for (auto &s : fld::split(cfg.get("Panel", "DisabledApplets", ""), ','))
    if (!fld::trim(s).empty()) disabled.push_back(fld::trim(s));
  P.plugins = applets::load(applets::search_dirs(FLD_LIBDIR), disabled, host);
}

void relayout() {
  if (!P.win) return;
  int W = P.win->w(), H = P.win->h();
  int x = 4;
  P.menu_btn->resize(x, 2, P.menu_btn->w(), H - 4);
  x += P.menu_btn->w() + 4;
  P.quick->resize(x, 2, P.quick->children() * 36, H - 4);
  int qx = x;
  for (int i = 0; i < P.quick->children(); i++) P.quick->child(i)->resize(qx + i * 36, 2, 34, H - 4);
  x += P.quick->w() + 8;
  if (P.pager && P.pager->visible()) {
    P.pager->resize(x, 2, P.pager->w(), H - 4);
    x += P.pager->w() + 8;
  }
  // right side, right to left
  int r = W - 4;
  P.power->resize(r - 34, 2, 34, H - 4);
  r -= 36;
  if (P.bell && P.bell->visible()) {
    P.bell->resize(r - 34, 2, 34, H - 4);
    r -= 36;
  }
  if (P.qsettings && P.qsettings->visible()) {
    P.qsettings->resize(r - 34, 2, 34, H - 4);
    r -= 36;
  }
  r -= 2;
  fl_font(FL_HELVETICA, 14);
  int cw = (int)fl_width(P.clock->label() ? P.clock->label() : "00:00") + 24;
  P.clock->resize(r - cw, 2, cw, H - 4);
  r -= cw + 2;
  if (P.battery->visible()) {
    int bw = (int)fl_width(P.battery->label() ? P.battery->label() : "100%") + 40;
    P.battery->resize(r - bw, 2, bw, H - 4);
    r -= bw + 2;
  }
  if (P.weather && P.weather->visible()) {
    fl_font(FL_HELVETICA, 14);
    int ww = (int)fl_width(P.weather->label() ? P.weather->label() : "00°") + 40;
    P.weather->resize(r - ww, 2, ww, H - 4);
    r -= ww + 2;
  }
  if (P.sysmon && P.sysmon->visible()) {
    P.sysmon->resize(r - 60, 2, 60, H - 4);
    r -= 62;
  }
  if (P.privacy && P.privacy->visible()) {
    int pw = P.privacy->w();
    P.privacy->resize(r - pw, 2, pw, H - 4);
    r -= pw + 2;
  }
  // applet plugins keep their own width
  for (auto it = P.plugins.rbegin(); it != P.plugins.rend(); ++it) {
    Fl_Widget *w = (Fl_Widget *)it->widget;
    if (!w->visible()) continue;
    w->resize(r - w->w(), 2, w->w(), H - 4);
    r -= w->w() + 2;
  }
  for (fld::FlatButton *b : {P.nightlight, P.clipboard, P.printer, P.bluetooth}) {
    if (b && b->visible()) {
      b->resize(r - 34, 2, 34, H - 4);
      r -= 36;
    }
  }
  if (P.network && P.network->visible()) {
    P.network->resize(r - 34, 2, 34, H - 4);
    r -= 36;
  }
  if (P.keyboard && P.keyboard->visible()) {
    P.keyboard->resize(r - 34, 2, 34, H - 4);
    r -= 36;
  }
  if (P.volume->visible()) {
    P.volume->resize(r - 34, 2, 34, H - 4);
    r -= 36;
  }
  P.tasks->resize(x, 2, std::max(10, r - x - 8), H - 4);
  relayout_tasks();
  // hidden applets stay outside the panel: a hidden one left at 0,0 that
  // redraws itself on a timer (battery, weather, ...) marks the menu button's
  // place as damaged without drawing it, and on Wayland a stale buffer shows
  // through there ("Apps" cut to "ɔs")
  for (int i = 0; i < P.win->children(); i++) {
    Fl_Widget *c = P.win->child(i);
    if (!c->visible()) c->position(-c->w() - 100, 2);
  }
  P.win->redraw();
}

// ---- right-click menus ----------------------------------------------------------------------

std::map<Fl_Widget *, std::function<void(fld::Menu &)>> &context_menus() {
  static std::map<Fl_Widget *, std::function<void(fld::Menu &)>> m;
  return m;
}

void panel_context_menu(Fl_Widget *w, std::function<void(fld::Menu &)> fill) { context_menus()[w] = std::move(fill); }

void panel_menu_items(fld::Menu &m) {
  m.item(_("Panel Settings…"), [] { fld::spawn({"fl-settings", "panel"}); });
}

// the panel's own menu (a right click on an empty part)
static void panel_menu() {
  fld::Menu m;
  m.item(_("Task Manager…"), [] { fld::spawn({"fl-taskmgr"}); });
  m.item(_("Applications…"), [] { fld::toggle_launcher(); }).divider();
  m.item(_("Lock Screen"), [] { fld::lock_screen(); }, fld::can_lock() ? 0 : FL_MENU_INACTIVE).divider();
  nightlight_menu_items(m);
#ifdef FLD_HAVE_NOTIFY
  dnd_menu_items(m);
#endif
  weather_menu_items(m);
  if (!P.sysmon || !P.sysmon->visible())
    m.item(_("Show a System Monitor"), [] {
      fld::Ini c;
      c.load(fld::fld_config_dir() + "/panel.ini");
      c.set_bool("Panel", "SystemMonitor", true);
      c.save(fld::fld_config_dir() + "/panel.ini");
    });
  m.divider();
  panel_menu_items(m);
  m.item(_("Settings…"), [] { fld::spawn({"fl-settings"}); });
  m.popup();
}

// the innermost visible widget under x, y
static Fl_Widget *panel_widget_at(Fl_Group *g, int x, int y) {
  for (int i = g->children() - 1; i >= 0; i--) {
    Fl_Widget *c = g->child(i);
    if (!c->visible() || x < c->x() || y < c->y() || x >= c->x() + c->w() || y >= c->y() + c->h()) continue;
    if (Fl_Group *cg = c->as_group()) {
      Fl_Widget *in = panel_widget_at(cg, x, y);
      return in ? in : c;
    }
    return c;
  }
  return nullptr;
}

class PanelWindow : public Fl_Double_Window {
public:
  using Fl_Double_Window::Fl_Double_Window;
  int handle(int e) override {
    if (e == FL_PUSH && Fl::event_button() == FL_RIGHT_MOUSE) {
      Fl_Widget *w = panel_widget_at(this, Fl::event_x(), Fl::event_y());
      auto it = w ? context_menus().find(w) : context_menus().end();
      if (it != context_menus().end()) {
        fld::Menu m;
        it->second(m);
        m.popup();
        return 1;
      }
      // task buttons have their own menu
      if (!w || w == P.tasks || w == P.quick) {
        panel_menu();
        return 1;
      }
    }
    return Fl_Double_Window::handle(e);
  }
  void resize(int X, int Y, int W, int H) override {
    Fl_Double_Window::resize(X, Y, W, H);
    relayout();
  }
  void draw() override {
    // the panel colour, not the scheme's window background (plastic tiles
    // one in, which showed between the buttons as a lighter strip)
    fl_color(panel_bg());
    fl_rectf(0, 0, w(), h());
    draw_children();
    // thin separator line towards the screen
    fl_color(panel_is_light() ? fld::palette().border : panel_shade(0.2f));
    if (P.top) fl_xyline(0, h() - 1, w());
    else fl_xyline(0, 0, w());
  }
};

// Timers wake the panel only as often as needed (it runs on battery-powered
// laptops): the clock when its text can change, the volume only without the
// PipeWire backend (which reports changes), the battery every 30 s.
static double now_s() {
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static void clock_tick(void *) {
  update_clock();
  // recomputed from the wall clock each time, so a resume from suspend or a
  // changed time zone is right at the next firing; 50 ms after the change
  // so that the new minute has surely begun
  Fl::add_timeout(fld::strftime_next_change(P.clock_fmt, now_s()) + 0.05, clock_tick);
}

static bool volume_polled() {
#ifdef FLD_HAVE_AUDIO
  return !g_audio;
#else
  return true;
#endif
}

static void volume_tick(void *) {
  if (!volume_polled()) return;
  query_volume();
  update_volume_widget();
  Fl::repeat_timeout(3.0, volume_tick);
}

static void battery_tick(void *) {
#ifdef FLD_HAVE_POWER
  if (!power_indicator_active()) update_battery();
#else
  update_battery();
#endif
  Fl::repeat_timeout(30.0, battery_tick);
}

void panel_icon(fld::FlatButton *b, const std::string &name, const char *fallback) {
  Fl_Image *img = fld::symbolic_icon(name, 18, panel_fg());
  if (!img && fallback) img = fld::symbolic_icon(fallback, 18, panel_fg());
  b->icon_image(img);
}

fld::FlatButton *make_btn(int w, const char *icon, const char *tip, Fl_Callback *cb) {
  auto *b = new fld::FlatButton(0, 0, w, PANEL_H - 4);
  b->color(panel_bg());
  b->labelcolor(panel_fg());
  b->labelsize(14);
  b->hover_color(panel_hover());
  if (icon) b->icon_name(icon, 20);
  if (tip) b->copy_tooltip(tip);
  b->callback(cb);
  return b;
}

// Everything that the panel reads at start; when it changes the panel restarts.
static std::string settings_signature() {
  fld::Ini p, d, w;
  p.load(fld::fld_config_dir() + "/panel.ini");
  d.load(fld::desktop_config_path());
  w.load(fld::fld_config_dir() + "/wm.ini");
  std::string sig = p.to_string() + "|" + w.get("behaviour", "panel_position", "bottom");
  for (const char *k : {"Theme", "Accent", "Font", "FontSize", "Scheme", "IconsFollowAccent", "PanelTheme"})
    sig += "|" + d.get("Appearance", k);
  return sig + "|" + d.get("General", "IconTheme");
}

int main(int argc, char **argv) {
  // fl-panel --action <name> [arg]: the keys (fl-wm), before any window
  if (argc >= 3 && !strcmp(argv[1], "--action")) {
    std::string a = argv[2];
    for (int i = 3; i < argc; i++) a += std::string(" ") + argv[i];
    return panel_action_main(a);
  }
  fld::init_app("fldesktop.panel", argc, argv);
  // The shell window is borderless and fl-wm knows it by its title; any other
  // window (dialogs, fl_choice) gets an ordinary app id, or fl-wm would give
  // it the shell role too.
  Fl_Window::default_xclass("fl-panel");
  static int s_argc = argc;
  static char **s_argv = argv;
  static std::string s_sig = settings_signature();
  auto check_restart = [] {
    if (settings_signature() == s_sig) return;
#ifdef FLD_HAVE_NOTIFY
    fld::notify_server_flush(); // the panel after the restart reads it
#endif
    fld::restart_self(s_argc, s_argv);
  };
  static fld::ConfigWatcher w1(fld::fld_config_dir() + "/panel.ini", check_restart);
  static fld::ConfigWatcher w2(fld::desktop_config_path(), check_restart);
  static fld::ConfigWatcher w3(fld::fld_config_dir() + "/wm.ini", check_restart);
  fld::Ini cfg;
  cfg.load(fld::fld_config_dir() + "/panel.ini");
  std::string wm_pos;
  {
    fld::Ini wm;
    wm.load(fld::fld_config_dir() + "/wm.ini");
    wm_pos = fld::lower(wm.get("behaviour", "panel_position", "bottom"));
  }
  P.top = wm_pos == "top";
  P.clock_fmt = cfg.get("Clock", "Format", P.clock_fmt);
  std::string quick = cfg.get("Panel", "QuickLaunch", "fl-files;fl-term;fl-edit");
  for (auto &d : fld::list_dir("/sys/class/power_supply")) {
    std::string type;
    fld::read_file("/sys/class/power_supply/" + d + "/type", type);
    if (fld::trim(type) == "Battery") { P.bat_path = "/sys/class/power_supply/" + d; break; }
  }

  P.win = new PanelWindow(1024, PANEL_H, "fldesktop.panel");
  // Escape must not close the panel (FLTK's default for a window): after a
  // popup closes the panel keeps the keyboard, and a second Escape quit it
  P.win->callback([](Fl_Widget *w, void *) {
    if ((Fl::event() == FL_SHORTCUT || Fl::event() == FL_KEYBOARD) && Fl::event_key() == FL_Escape) return;
    w->hide();
  });
  P.win->color(panel_bg());
  P.win->box(FL_FLAT_BOX);
  P.win->border(0);

  P.menu_btn = make_btn(96, "start-here", _("Applications (Super+Space)"), launcher_cb);
  P.menu_btn->copy_label(_("Apps"));
  if (!fld::icon("start-here", 20)) P.menu_btn->icon_name("view-app-grid-symbolic", 20);
  if (!fld::icon("start-here", 20) && !fld::icon("view-app-grid-symbolic", 20))
    P.menu_btn->icon_name("applications-other", 20);

  panel_context_menu(P.menu_btn, [](fld::Menu &m) {
    m.item(_("Open Applications"), [] { fld::toggle_launcher(); }).divider();
    m.item(_("Task Manager…"), [] { fld::spawn({"fl-taskmgr"}); });
    m.item(_("Settings…"), [] { fld::spawn({"fl-settings"}); }).divider();
    panel_menu_items(m);
  });

  P.quick = new Fl_Group(0, 0, 10, PANEL_H);
  static std::vector<std::unique_ptr<fld::DesktopEntry>> quick_entries;
  for (auto &id : fld::split(quick, ';')) {
    auto e = std::make_unique<fld::DesktopEntry>();
    if (!fld::find_application(fld::trim(id), *e)) continue;
    auto *b = make_btn(34, nullptr, e->name.c_str(), quick_cb);
    b->icon_name(e->icon.c_str(), 22);
    b->user_data(e.get());
    fld::DesktopEntry *ep = e.get();
    panel_context_menu(b, [ep](fld::Menu &m) { quick_menu(ep, m); });
    quick_entries.push_back(std::move(e));
  }
  P.quick->end();
#ifdef FLD_HAVE_PAGER
  // the workspace pager: Pager=auto (when fl-wm has several workspaces) | never
  if (fld::lower(cfg.get("Panel", "Pager", "auto")) != "never") P.pager = pager_create();
#endif

  P.tasks = new Fl_Group(0, 0, 10, PANEL_H);
  P.tasks->end();
  P.tasks->box(FL_NO_BOX);

  P.volume = make_volume_button(0, 0, 34, PANEL_H - 4);
  P.volume->color(panel_bg());
  P.volume->hover_color(panel_hover());
  P.volume->callback(volume_cb);
  panel_context_menu(P.volume, volume_menu);
  P.volume->hide();
  // on-screen keyboard button: KeyboardButton=auto (no physical keyboard) | always | never
  std::string kb_mode = fld::lower(cfg.get("Panel", "KeyboardButton", "auto"));
  if (kb_mode == "always" || (kb_mode == "auto" && !have_physical_keyboard())) {
    P.keyboard = make_btn(34, "input-keyboard", "On-screen keyboard",
                          [](Fl_Widget *, void *) { fld::spawn({"fl-osk"}); });
    if (!fld::icon("input-keyboard", 20)) P.keyboard->copy_label("⌨");
    panel_context_menu(P.keyboard, [](fld::Menu &m) {
      m.item(_("Show On-screen Keyboard"), [] { fld::spawn({"fl-osk"}); });
      m.item(_("Keyboard Settings…"), [] { fld::spawn({"fl-settings", "keyboard"}); }).divider();
      panel_menu_items(m);
    });
  }
#ifdef FLD_HAVE_NM
  P.network = make_btn(34, "network-wired", _("Network"), [](Fl_Widget *w, void *) { network_popup(w); });
  panel_context_menu(P.network, network_context_menu);
  P.network->hide();
#endif
#ifdef FLD_HAVE_BLUETOOTH
  Fl::lock();
  P.bluetooth = bluetooth_indicator_create();
#endif
#ifdef FLD_HAVE_PRINTERS
  P.printer = printer_indicator_create();
#endif
  P.nightlight = nightlight_indicator_create();
  P.weather = weather_create();
  P.sysmon = sysmon_create(cfg.get_bool("Panel", "SystemMonitor", false));
  P.privacy = privacy_create(cfg.get_bool("Panel", "PrivacyIndicator", true));
  P.clipboard = clipboard_indicator_create();
  P.battery = make_btn(70, "battery-good", _("Battery"), nullptr);
  P.battery->hide();
#ifdef FLD_HAVE_POWER
  Fl::lock();
  power_indicator_start(P.battery);
#endif
#ifdef FLD_HAVE_UDISKS
  Fl::lock();
  drives_start();
#endif
  P.clock = make_btn(140, nullptr, nullptr, clock_cb);
  panel_context_menu(P.clock, clock_menu);
#ifdef FLD_HAVE_NOTIFY
  Fl::lock();
  {
    // the panel is the notification server: one process less than with
    // fl-notifyd, which D-Bus starts only when no panel runs (it gives the
    // name back here: replace)
    fld::NotifyServerOptions o;
    o.who = "fl-panel";
    o.replace = true;
    o.history_file = fld::notify_history_file();
    fld::notify_server_start(o);
  }
  P.bell = notify_indicator_create();
#endif
  load_plugins(cfg);
  P.qsettings = quick_settings_create();
  if (!cfg.get_bool("Panel", "QuickSettings", true)) P.qsettings->hide();
  P.power = make_btn(34, "system-shutdown", _("Power"), power_cb);
  if (Fl_Image *pi = fld::symbolic_icon("system-shutdown", 18, panel_fg())) P.power->icon_image(pi);
  panel_context_menu(P.power, [](fld::Menu &m) {
    using fld::PowerAction;
    for (PowerAction a : {PowerAction::Lock, PowerAction::LogOut, PowerAction::Suspend, PowerAction::Reboot,
                          PowerAction::PowerOff}) {
      m.item(fld::power_label(a), [a] { fld::confirm_power(a); },
             fld::can_power(a) ? 0 : FL_MENU_INACTIVE);
      if (a == PowerAction::LogOut) m.divider();
    }
    m.divider();
    m.item(_("Power Settings…"), [] { fld::spawn({"fl-settings", "power"}); });
  });
  P.win->end();
  P.win->resizable(P.tasks);
  P.win->size_range(200, PANEL_H, 0, PANEL_H);

  update_clock();
#ifdef FLD_HAVE_AUDIO
  Fl::lock();
  g_audio = AudioBackend::create();
  if (g_audio) {
    g_audio->on_changed = audio_changed;
    g_audio->on_connection = [](bool) { audio_changed(); };
  }
#endif
#ifdef FLD_HAVE_NM
  Fl::lock();
  nm::Client::get().on_changed = network_changed;
  // the panel also answers NetworkManager's requests for Wi-Fi passwords
  nm::Client::get().start_secret_agent([](const std::string &ssid, std::function<void(const std::string &)> reply) {
    reply(nm::ask_wifi_password(ssid, true));
  });
#endif
  query_volume();
  update_volume_widget();
  update_battery();
  relayout();
  Fl::lock();
  panel_actions_listen(cfg.get_bool("Panel", "OSD", true));

  // A layer surface along the screen edge that reserves its height; the
  // compositor gives it the output's width. Without layer-shell it is an
  // ordinary borderless window fl-wm knows by its title, and follows the
  // screen size itself (FLTK ignores configure sizes for those).
  P.win->size(Fl::w(), PANEL_H);
  fld::LayerConfig layer;
  layer.layer = fld::LayerConfig::Top;
  layer.anchor = fld::LayerConfig::AnchorLeft | fld::LayerConfig::AnchorRight |
                 (P.top ? fld::LayerConfig::AnchorTop : fld::LayerConfig::AnchorBottom);
  layer.exclusive_zone = PANEL_H;
  layer.keyboard = fld::LayerConfig::KeyboardOnDemand;
  layer.ns = "fldesktop.panel";
  if (!fld::show_as_layer(P.win, layer)) { // not show(argc, argv): it resets the theme colors
    Fl::add_handler([](int e) -> int {
      if (e == FL_SCREEN_CONFIGURATION_CHANGED) P.win->size(Fl::w(), PANEL_H);
      return 0;
    });
    P.win->show();
  }
  wl_display *dpy = fl_wl_display();
  if (dpy) {
    wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &kRegListener, nullptr);
    wl_display_roundtrip(dpy);
    if (!g_ftl_mgr) fprintf(stderr, "fl-panel: compositor lacks wlr-foreign-toplevel-management\n");
  } else {
    fprintf(stderr, "fl-panel: needs a Wayland session\n");
  }
  clock_tick(nullptr);
  if (volume_polled()) Fl::add_timeout(3.0, volume_tick);
  Fl::add_timeout(1.0, battery_tick);
  return Fl::run();
}
