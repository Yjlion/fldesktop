// Devices: Removable Media, Printers and Bluetooth as the tabs of one page.
// Each stays a page of its own id (fl-settings printers opens its tab) and
// gives its tab through PageInfo::create_tab; a page this build left out
// (no CUPS, no BlueZ) is simply not a tab.
#include "fld/i18n.h"
#include <FL/Fl.H>
#include <FL/Fl_Tabs.H>

#include "fld/widgets.h"
#include "settings_common.h"
#include "settings_page.h"

namespace fld {
namespace {

class DevicesPage : public Fl_Group {
public:
  DevicesPage(int X, int Y, int W, int H) : Fl_Group(X, Y, W, H) {
    int cy;
    Fl_Group *g = page_group(X, Y, W, H, N_("Devices"), cy);
    resizable(g);
    Fl_Tabs *tabs = new fld::Tabs(X + 8, cy - 8, W - 16, H - (cy - Y));
    int ty = cy - 8 + 30, tw = W - 16, th = H - (ty - Y) - 8; // to the tabs' bottom (they end 8 px up)
    Fl_Group *first = nullptr;
    // the labels are the pages' titles: that is how their ids find the tab
    for (auto &p : all_pages()) {
      if (p.merged_into != "devices" || !p.create_tab) continue;
      Fl_Group *t = p.create_tab(X + 8, ty, tw, th);
      t->copy_label(p.title.c_str());
      if (!first) first = t;
    }
    tabs->end();
    if (first) tabs->resizable(first);
    g->resizable(tabs);
    g->end();
    end();
  }
};

Fl_Group *create(int x, int y, int w, int h) { return new DevicesPage(x, y, w, h); }

} // namespace

PageInfo page_devices() {
  return {"devices", _("Devices"), "drive-removable-media", "Hardware",
          _("devices hardware usb drives removable media printers bluetooth"), create};
}

} // namespace fld
