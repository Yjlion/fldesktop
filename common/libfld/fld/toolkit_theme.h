// Gives GTK and Qt programs the desktop's look: light or dark, the accent
// colour, the window, view and title bar colours, the icon and cursor themes,
// the font and the title bar buttons, from desktop.ini [Appearance] and
// wm.ini ([appearance] title bar colours, [cursor]). Firefox, Chrome (its
// "GTK" theme) and LibreOffice (its gtk3 backend) draw with GTK 3.
//
//  GTK 3: ~/.config/gtk-3.0/settings.ini and a marked block in gtk.css
//  GTK 4: ~/.config/gtk-4.0/settings.ini (icons, font) and gtk.css
//         (libadwaita also reads the accent from the desktop portal)
//  GSettings: GTK 3 under Wayland reads the theme, cursor, fonts and title
//         bar buttons from org.gnome.desktop.interface (dconf) rather than
//         settings.ini, so they are written there too, in an fldesktop
//         session only
//  Qt:    qt5ct / qt6ct colour schemes, ~/.config/qt{5,6}ct/colors/fldesktop.conf,
//         and qt{5,6}ct.conf when it is missing or already ours
//  KDE:   a "FLDesktop" colour scheme in ~/.config/kdeglobals (unless the
//         user has a scheme of their own there)
//  Flatpak: read-only xdg-config/gtk-3.0, gtk-4.0 and kdeglobals grants and
//         QT_QPA_PLATFORMTHEME=kde for all apps in
//         $XDG_DATA_HOME/flatpak/overrides/global, so sandboxed GTK and Qt
//         programs take the same colours
//
// Everything outside the marked block of gtk.css, and other keys of the
// settings files, are kept. [Appearance] ToolkitColors=false turns it off.
#pragma once
#include <string>

namespace fld {
class Ini;

struct ToolkitTheme {
  bool dark = false, high_contrast = false;
  std::string accent = "#3584e4", accent_fg = "#ffffff";
  std::string window, base, text, text_dim, border, button;
  // fl-wm's title bars: GTK header bars (Firefox's and Chrome's tab strips)
  std::string headerbar, headerbar_fg, headerbar_backdrop, headerbar_backdrop_fg;
  // GTK 3: "fldesktop" / "fldesktop-dark" (Adwaita under a name of its own,
  // so Firefox takes its colours from GTK) when installed, else Adwaita;
  // HighContrast / HighContrastInverse for high contrast
  std::string gtk_theme = "Adwaita";
  std::string icon_theme;      // "" leaves it alone
  std::string cursor_theme;    // "" leaves it alone
  int cursor_size = 0;         // 0 leaves it alone
  // fl-wm's buttons, for programs that draw their own title bar
  std::string button_layout = ":minimize,maximize,close";
  std::string font = "Sans", mono_font = "Monospace";
  int font_pt = 11;            // with [Appearance] TextScale
  int font_pt_unscaled = 11, mono_pt = 11;
  double text_scale = 1.0;
};

// The theme from desktop.ini and, when given, wm.ini (only the values;
// nothing is written). Without wm.ini the title bars are fl-wm's defaults
// and the cursor is left alone.
ToolkitTheme toolkit_theme_from(const Ini &desktop, const Ini *wm = nullptr);

// The text between the markers; and `css` with the block replaced (or added)
std::string gtk_accent_css(const ToolkitTheme &t, int gtk_major);
std::string replace_marked_block(const std::string &css, const std::string &block);
// A qt5ct / qt6ct colour scheme file (qt 6 has one more role: Accent)
std::string qtct_color_scheme(const ToolkitTheme &t, int qt_major);

// kdeglobals with the theme's colour scheme merged in; returned unchanged
// when it names a colour scheme other than ours
std::string kdeglobals_colors(const std::string &existing, const ToolkitTheme &t);
// The Flatpak overrides text with the read-only GTK and KDE config grants and
// QT_QPA_PLATFORMTHEME=kde added (other groups, keys and filesystems kept; a
// "!" revocation or a platform theme set by the user is respected)
std::string flatpak_theme_overrides(const std::string &overrides);

// GNOME's accent-color name ("blue", "slate", ...) nearest to a "#rrggbb"
std::string gnome_accent_name(const std::string &hex);

// Writes org.gnome.desktop.interface (gtk-theme, color-scheme, accent-color,
// icon and cursor theme, fonts), org.gnome.desktop.wm.preferences
// button-layout and the high contrast switch to GSettings: only the keys
// whose schema is installed and whose value differs. Does nothing outside an
// fldesktop session (XDG_CURRENT_DESKTOP), without GIO or with GSettings'
// memory backend; returns whether it wrote.
bool export_gsettings(const ToolkitTheme &t);

// Chrome, Chromium and browsers built on them use GTK's colours only in their
// "GTK" mode, which they pick by themselves only under GNOME, Xfce and a few
// other desktops. This sets it (extensions.theme.system_theme = 1) in each
// profile's Preferences under config_dir (default: $XDG_CONFIG_HOME) that
// never chose a mode nor installed a theme, while the browser isn't running.
// Returns the number of profiles changed.
int chrome_default_gtk_theme(const std::string &config_dir = "");

// Writes all the files under config_dir (default: $XDG_CONFIG_HOME) and the
// Flatpak overrides under data_dir (default: $XDG_DATA_HOME, but only when
// config_dir is the default too). wm.ini is `wm`, or, with the default
// config_dir, ~/.config/fldesktop/wm.ini; GSettings are written only with
// the default config_dir. Returns false if [Appearance] ToolkitColors is off
// or nothing could be written.
bool export_toolkit_theme(const Ini &desktop, const std::string &config_dir = "",
                          const std::string &data_dir = "", const Ini *wm = nullptr);
// Reads desktop.ini first
bool export_toolkit_theme();

} // namespace fld
