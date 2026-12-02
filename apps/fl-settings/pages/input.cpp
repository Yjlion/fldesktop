// Input: Keyboard, Shortcuts, Mouse & Touchpad and Tablet & Pen as the tabs of
// one page. Each stays a page of its own id (fl-settings keyboard opens its
// tab), see merged_into in their PageInfo.
#include "fld/i18n.h"
#include <FL/Fl.H>

#include <FL/Fl_Tabs.H>

#include "fld/widgets.h"
#include "settings_common.h"
#include "settings_page.h"

namespace fld {

Fl_Group *keyboard_tab(int x, int y, int w, int h);   // pages/keyboard.cpp
Fl_Group *shortcuts_tab(int x, int y, int w, int h);  // pages/shortcuts.cpp
Fl_Group *mouse_tab(int x, int y, int w, int h);      // pages/mouse.cpp
Fl_Group *tablet_tab(int x, int y, int w, int h);     // pages/tablet.cpp

namespace {

class InputPage : public Fl_Group {
public:
  InputPage(int X, int Y, int W, int H) : Fl_Group(X, Y, W, H) {
    int cy;
    Fl_Group *g = page_group(X, Y, W, H, N_("Input"), cy);
    resizable(g);
    Fl_Tabs *tabs = new fld::Tabs(X + 8, cy - 8, W - 16, H - (cy - Y));
    int ty = cy - 8 + 30, tw = W - 16, th = H - (ty - Y) - 8; // to the tabs' bottom (they end 8 px up)
    // the labels are the pages' titles: that is how their ids find the tab
    Fl_Group *kb = keyboard_tab(X + 8, ty, tw, th);
    kb->label(_("Keyboard"));
    shortcuts_tab(X + 8, ty, tw, th)->label(_("Shortcuts"));
    mouse_tab(X + 8, ty, tw, th)->label(_("Mouse & Touchpad"));
    tablet_tab(X + 8, ty, tw, th)->label(_("Tablet & Pen"));
    tabs->end();
    tabs->resizable(kb);
    g->resizable(tabs);
    g->end();
    end();
  }
};

Fl_Group *create(int x, int y, int w, int h) { return new InputPage(x, y, w, h); }

} // namespace

PageInfo page_input() {
  return {"input", _("Input"), "input-keyboard", "Hardware",
          _("input keyboard mouse touchpad trackpad tablet pen stylus shortcuts keys pointer"), create};
}

} // namespace fld
