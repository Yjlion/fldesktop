// Shared look & feel for all fldesktop programs
#pragma once
#include <FL/Enumerations.H>
#include <string>

class Fl_Window;

namespace fld {

struct Palette {
  bool dark;
  bool high_contrast; // [Appearance] Contrast=high: black and white, strong borders
  Fl_Color bg, bg2, fg, fg_dim, accent, accent_fg, selection, border, panel_bg, panel_fg, danger;
};

// Reads ~/.config/fldesktop/desktop.ini [Appearance] and applies the FLTK
// scheme, colors and fonts. `app_id` becomes the Wayland app_id of all windows
// (should match the program's .desktop file name without extension).
void init_app(const char *app_id, int argc = 0, char **argv = nullptr);
// Only the palette, scheme and fonts of init_app: no other threads (screen
// reader support), no crash handler. For launchers that exec another program
// at once (fl-dillo, fl-fltk-run): a thread still starting up in GLib while
// they change the environment and exec could abort.
void init_look(const char *app_id);
const Palette &palette();
// An app's own light or dark choice over desktop.ini's Theme: "light",
// "dark" or "auto" (follow the desktop, the default). Call before init_app(),
// or call reload_palette() afterwards.
void set_theme_override(const std::string &theme);
std::string theme_override_name();
// Reads the colours again (desktop.ini and the override) and applies them:
// FLTK's background and text colours, tooltips and the widget style. Widgets
// given palette() colours explicitly must be given them again; redraw after.
void reload_palette();
class Ini;
// Whether the panel is light: desktop.ini [Appearance] PanelTheme = light |
// dark | auto (the default: the same as Theme). High contrast ignores it.
bool panel_is_light_theme(const Ini &desktop);
// Monospace font index (FL_COURIER mapped to the configured mono font).
Fl_Font mono_font();
int mono_size();
int ui_font_size();
// A size designed for the default 14 px interface font, scaled to the
// configured one (FontSize, TextScale): list text, row heights.
int ui_size(int design_px);
std::string desktop_config_path();
// Reads the appearance from this file instead of ~/.config/fldesktop/desktop.ini
// (fl-greet: /etc/fldesktop/greeter.ini). Call before init_app().
void set_desktop_config_path(const std::string &path);
// Sets a window icon from an icon theme name.
void set_window_icon(Fl_Window *w, const char *icon_name);

} // namespace fld
