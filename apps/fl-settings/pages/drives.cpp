// Removable Media: what happens when a drive is plugged in ([Drives] in
// desktop.ini, used by fl-panel). A tab of Devices.
#include "fld/i18n.h"
#include <FL/Fl.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Button.H>

#include "fld/theme.h"
#include "fld/util.h"
#include "fld/widgets.h"
#include "settings_common.h"
#include "settings_page.h"

namespace fld {
namespace {

class DrivesPage : public Fl_Group {
public:
  ConfigFile desk{desktop_ini_path()};
  Fl_Check_Button *automount, *autoopen;

  DrivesPage(int X, int Y, int W, int H, bool tab = false) : Fl_Group(X, Y, W, H) {
    int cy;
    Fl_Group *g = tab ? tab_group(X, Y, W, H, cy) : page_group(X, Y, W, H, N_("Removable Media"), cy);
    resizable(g);
    Form f(g, X + 24, cy, std::min(W - 48, 640));
    int wx, wy, ww;
    auto cb = [](Fl_Widget *, void *d) { ((DrivesPage *)d)->save(); };
    f.heading(_("When a Drive Is Plugged In"));
    f.row("", 26, wx, wy, ww);
    automount = new fld::CheckButton(wx, wy, ww, 26, _("Mount it"));
    automount->value(desk.ini.get_bool("Drives", "Automount", true));
    automount->callback(cb, this);
    f.row("", 26, wx, wy, ww);
    autoopen = new fld::CheckButton(wx, wy, ww, 26, _("Open it in Files"));
    autoopen->value(desk.ini.get_bool("Drives", "AutoOpen", false));
    autoopen->callback(cb, this);
    f.note(_("Otherwise a notification offers to open it. Encrypted drives ask for their passphrase in Files."), 2);
    f.space(12);
    f.note(_("Drives are listed in the sidebar of Files: click one to mount it, the eject button to remove it safely."), 2);
    if (!which("fl-disks").empty()) {
      f.heading(_("Disks and Partitions"));
      f.row("", 30, wx, wy, ww);
      Fl_Button *disks = new Fl_Button(wx, wy, 160, 30, _("Open Disks…"));
      disks->tooltip(_("Partition, format and resize drives, back them up to images, check their health"));
      disks->callback([](Fl_Widget *, void *) { spawn({"fl-disks"}); });
      f.note(_("Disks is an advanced tool: changing partitions can erase the data on a drive."), 1);
    }
    f.space(8);
    reset_page_button(f.widget_x(), f.y(), {{desktop_ini_path(), {{"Drives", "Automount"}, {"Drives", "AutoOpen"}}}});
    g->end();
    end();
    update();
  }
  void update() { automount->value() ? autoopen->activate() : autoopen->deactivate(); }
  void save() {
    update();
    desk.ini.load(desk.path);
    desk.ini.set_bool("Drives", "Automount", automount->value() != 0);
    desk.ini.set_bool("Drives", "AutoOpen", autoopen->value() != 0);
    desk.save();
  }
};

Fl_Group *create(int x, int y, int w, int h) { return new DrivesPage(x, y, w, h); }
// a tab of Devices (pages/devices.cpp)
Fl_Group *create_tab(int x, int y, int w, int h) { return new DrivesPage(x, y, w, h, true); }

} // namespace

PageInfo page_drives() {
  return {"drives", _("Removable Media"), "drive-removable-media", "Hardware",
          _("usb stick drive disk mount automount removable media sd card eject"), create, "devices", create_tab};
}

} // namespace fld
