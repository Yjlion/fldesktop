// Screen Lock: idle timeout, lock on suspend, what the lock screen shows
#include "fld/i18n.h"
#include <FL/Fl.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Spinner.H>

#include "fld/pickers.h"
#include "fld/theme.h"
#include "fld/util.h"
#include "fld/widgets.h"
#include "settings_common.h"
#include "settings_page.h"

namespace fld {
namespace {

class LockPage : public Fl_Group {
public:
  ConfigFile desk{desktop_ini_path()}, wm{wm_ini_path()};
  Fl_Check_Button *auto_lock, *auto_blank, *on_suspend, *clock, *clock24, *keyboard, *same_bg;
  Fl_Spinner *minutes, *blank_minutes;
  WallpaperGallery *gallery;

  LockPage(int X, int Y, int W, int H) : Fl_Group(X, Y, W, H) {
    int cy;
    Fl_Group *g = page_group(X, Y, W, H, N_("Screen Lock"), cy);
    resizable(g);
    Form f(g, X + 24, cy, std::min(W - 48, 640));
    int wx, wy, ww;
    auto cb = [](Fl_Widget *, void *d) { ((LockPage *)d)->save(); };

    f.heading(_("Locking"));
    int idle = wm.ini.get_int("lock", "idle_minutes", 0);
    f.row("", 28, wx, wy, ww);
    auto_lock = new fld::CheckButton(wx, wy, 230, 28, _("Lock the screen after"));
    auto_lock->value(idle > 0);
    auto_lock->callback(cb, this);
    minutes = new Fl_Spinner(wx + 236, wy, 70, 28);
    minutes->range(1, 240);
    minutes->value(idle > 0 ? idle : 10);
    minutes->callback(cb, this);
    Fl_Box *mlabel = new Fl_Box(wx + 312, wy, 200, 28, _("minutes of inactivity"));
    mlabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    // [power] blank_minutes may be fractional; the default is 10
    double blank = wm.ini.get_double("power", "blank_minutes", 10);
    f.row("", 28, wx, wy, ww);
    auto_blank = new fld::CheckButton(wx, wy, 230, 28, _("Turn the screen off after"));
    auto_blank->value(blank > 0);
    auto_blank->callback(cb, this);
    blank_minutes = new Fl_Spinner(wx + 236, wy, 70, 28);
    blank_minutes->range(1, 240);
    blank_minutes->value(blank >= 1 ? (int)blank : 10);
    blank_minutes->callback(cb, this);
    Fl_Box *blabel = new Fl_Box(wx + 312, wy, 200, 28, _("minutes of inactivity"));
    blabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    f.note(_("Programs playing a video or a presentation can hold the lock and the screen off."));
    f.row("", 26, wx, wy, ww);
    on_suspend = new fld::CheckButton(wx, wy, ww, 26, _("Lock the screen before the computer suspends"));
    on_suspend->value(desk.ini.get_bool("Lock", "OnSuspend", true));
    on_suspend->callback(cb, this);
    f.row("", 30, wx, wy, ww);
    Fl_Button *now = new Fl_Button(wx, wy, 140, 30, _("Lock Now"));
    now->callback([](Fl_Widget *, void *) { spawn({"fl-lock"}); });
    Fl_Box *hint = new Fl_Box(wx + 150, wy, ww - 150, 30, _("or press Super+L"));
    hint->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    hint->labelcolor(palette().fg_dim);

    f.heading(_("Lock Screen"));
    f.row("", 26, wx, wy, ww);
    clock = new fld::CheckButton(wx, wy, 200, 26, _("Show the clock"));
    clock->value(desk.ini.get_bool("Lock", "ShowClock", true));
    clock->callback(cb, this);
    clock24 = new fld::CheckButton(wx + 210, wy, 200, 26, _("24-hour clock"));
    clock24->value(desk.ini.get_bool("Lock", "Clock24", true));
    clock24->callback(cb, this);
    f.row("", 26, wx, wy, ww);
    keyboard = new fld::CheckButton(wx, wy, ww, 26, _("Offer the on-screen keyboard"));
    keyboard->value(desk.ini.get_bool("Lock", "Keyboard", true));
    keyboard->callback(cb, this);
    f.row(_("Background:"), 26, wx, wy, ww);
    std::string bg = expand_tilde(desk.ini.get("Lock", "Background", ""));
    same_bg = new fld::CheckButton(wx, wy, ww, 26, _("The desktop wallpaper"));
    same_bg->value(bg.empty());
    same_bg->callback([](Fl_Widget *, void *d) {
      LockPage *p = (LockPage *)d;
      if (p->same_bg->value()) p->gallery->deactivate();
      else p->gallery->activate();
      p->save();
    }, this);
    f.row("", 96, wx, wy, ww);
    gallery = new WallpaperGallery(wx, wy, ww, 96);
    gallery->load(WallpaperGallery::default_dirs());
    if (!bg.empty()) {
      gallery->add_file(bg);
      gallery->value(bg);
    } else {
      gallery->deactivate();
    }
    gallery->callback(cb, this);
    f.space(8);
    reset_page_button(f.widget_x(), f.y(), {{desktop_ini_path(), {{"Lock", "OnSuspend"}, {"Lock", "ShowClock"}, {"Lock", "Clock24"}, {"Lock", "Keyboard"}, {"Lock", "Background"}}},
                       {wm_ini_path(), {{"lock", "idle_minutes"}, {"power", "blank_minutes"}}}});
    g->end();
    end();
    update();
  }

  void update() {
    if (auto_lock->value()) minutes->activate();
    else minutes->deactivate();
    if (auto_blank->value()) blank_minutes->activate();
    else blank_minutes->deactivate();
    if (clock->value()) clock24->activate();
    else clock24->deactivate();
  }

  void save() {
    update();
    desk.ini.load(desk.path);
    desk.ini.set_bool("Lock", "OnSuspend", on_suspend->value() != 0);
    desk.ini.set_bool("Lock", "ShowClock", clock->value() != 0);
    desk.ini.set_bool("Lock", "Clock24", clock24->value() != 0);
    desk.ini.set_bool("Lock", "Keyboard", keyboard->value() != 0);
    desk.ini.set("Lock", "Background", same_bg->value() ? "" : gallery->value());
    desk.save();
    wm.ini.load(wm.path);
    wm.ini.set_int("lock", "idle_minutes", auto_lock->value() ? (int)minutes->value() : 0);
    wm.ini.set_int("power", "blank_minutes", auto_blank->value() ? (int)blank_minutes->value() : 0);
    save_wm(wm);
  }
};

Fl_Group *create(int x, int y, int w, int h) { return new LockPage(x, y, w, h); }

}  // namespace

PageInfo page_lock() {
  return {"lock", _("Screen Lock"), "system-lock-screen", "Personal",
          _("lock screen locker idle timeout suspend password privacy blank screen off dpms power saving"), create};
}

}  // namespace fld
