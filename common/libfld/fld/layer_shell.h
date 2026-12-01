// Showing an FLTK window as a wlr-layer-shell surface (a panel, a desktop,
// a dock) instead of an ordinary toplevel.
//
// FLTK has no layer-shell support: it gives a borderless window an
// xdg_toplevel. A program that links fld-layer (CMake target, see
// common/libfld/CMakeLists.txt) lets show_as_layer() swap that role for a
// zwlr_layer_surface_v1 while FLTK shows the window: FLTK keeps drawing and
// handling input as usual, and its menus and tooltips become popups of the
// layer surface.
#pragma once
#include <functional>

class Fl_Window;

namespace fld {

struct LayerConfig {
  enum Layer { Background = 0, Bottom = 1, Top = 2, Overlay = 3 };
  enum Anchor { AnchorTop = 1, AnchorBottom = 2, AnchorLeft = 4, AnchorRight = 8,
                AnchorAll = 15 };
  enum Keyboard { KeyboardNone = 0, KeyboardExclusive = 1, KeyboardOnDemand = 2 };

  Layer layer = Top;
  unsigned anchor = 0;      // Anchor bits; anchored to two opposite edges = stretched
  int exclusive_zone = 0;   // >0 reserves space, -1 extends under other zones
  int margin_top = 0, margin_right = 0, margin_bottom = 0, margin_left = 0;
  Keyboard keyboard = KeyboardOnDemand;
  const char *ns = "fldesktop"; // the layer surface's namespace
  // The compositor closed the surface (its output went away). The default
  // shows the window again as a layer surface on whatever output is left.
  std::function<void(Fl_Window *)> on_closed;
};

// Whether the compositor offers wlr-layer-shell to this program. False on
// X11, under compositors without it, for sandboxed clients and when the
// environment sets FLD_NO_LAYER_SHELL.
bool layer_shell_available();

// Shows a borderless top-level window as a layer surface. Its size along
// an unstretched edge is the window's size. Returns false, without
// showing it, when layer-shell is not available: the caller then shows it
// the ordinary way.
bool show_as_layer(Fl_Window *win, const LayerConfig &cfg);

// Whether win is shown as a layer surface now.
bool is_layer(const Fl_Window *win);

// Changes the anchor, exclusive zone, margins or keyboard mode of a window
// show_as_layer() showed. The layer and namespace can't change.
void layer_update(Fl_Window *win, const LayerConfig &cfg);

} // namespace fld
