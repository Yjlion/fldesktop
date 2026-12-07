#include "fld/toolkit_theme.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cerrno>
#include <cstdlib>
#include <vector>

#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#include "fld/accents.h"
#include "fld/icons.h"
#include "fld/ini.h"
#include "fld/json.h"
#include "fld/theme.h"
#include "fld/util.h"

#ifdef FLD_HAVE_GIO
#define G_SETTINGS_ENABLE_BACKEND
#include <gio/gio.h>
#include <gio/gsettingsbackend.h>
#endif

namespace fld {

namespace {
const char *kBegin = "/* fldesktop begin: written from Settings > Appearance; changes here are replaced */";
const char *kEnd = "/* fldesktop end */";

bool valid_hex(const std::string &s) {
  if (s.size() != 7 || s[0] != '#') return false;
  for (size_t i = 1; i < 7; i++)
    if (!isxdigit((unsigned char)s[i])) return false;
  return true;
}

// black or white text, whichever reads better on c
std::string text_on_hex(const std::string &c) {
  unsigned v = (unsigned)strtoul(c.c_str() + 1, nullptr, 16);
  double r = ((v >> 16) & 255) / 255.0, g = ((v >> 8) & 255) / 255.0, b = (v & 255) / 255.0;
  auto lin = [](double x) { return x <= 0.03928 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4); };
  double l = 0.2126 * lin(r) + 0.7152 * lin(g) + 0.0722 * lin(b);
  return (1.05 / (l + 0.05)) >= ((l + 0.05) / 0.05) ? "#ffffff" : "#000000";
}

std::string mix(const std::string &a, const std::string &b, double t) {
  unsigned x = (unsigned)strtoul(a.c_str() + 1, nullptr, 16), y = (unsigned)strtoul(b.c_str() + 1, nullptr, 16);
  char buf[8];
  int c[3];
  for (int i = 0; i < 3; i++) {
    int sh = 16 - 8 * i;
    c[i] = (int)std::lround(((x >> sh) & 255) * (1 - t) + ((y >> sh) & 255) * t);
  }
  snprintf(buf, sizeof buf, "#%02x%02x%02x", c[0], c[1], c[2]);
  return buf;
}
} // namespace

ToolkitTheme toolkit_theme_from(const Ini &d, const Ini *wm) {
  ToolkitTheme t;
  const std::string A = "Appearance";
  t.dark = lower(d.get(A, "Theme", "light")) == "dark";
  t.high_contrast = lower(d.get(A, "Contrast", "normal")) == "high";
  std::string acc = trim(d.get(A, "Accent", "#3584e4"));
  t.accent = valid_hex(acc) ? lower(acc) : "#3584e4";
  // the same colours as the FLTK programs (theme.cpp)
  if (t.high_contrast) {
    t.accent = t.dark ? "#ffd700" : "#003da5";
    t.window = t.base = t.dark ? "#000000" : "#ffffff";
    t.text = t.dark ? "#ffffff" : "#000000";
    t.text_dim = t.dark ? "#dddddd" : "#222222";
    t.border = t.text;
    t.button = t.window;
  } else if (t.dark) {
    t.window = "#2b2d31"; t.base = "#1e1f22"; t.text = "#e6e6e6";
    t.text_dim = "#9a9da3"; t.border = "#45484e"; t.button = "#35383d";
  } else {
    t.window = "#eeeff1"; t.base = "#ffffff"; t.text = "#222428";
    t.text_dim = "#6b6f76"; t.border = "#c4c7cc"; t.button = "#f6f6f7";
  }
  t.accent_fg = text_on_hex(t.accent);
  if (t.high_contrast) {
    t.gtk_theme = t.dark ? "HighContrastInverse" : "HighContrast";
  } else {
    std::string own = t.dark ? "fldesktop-dark" : "fldesktop";
    bool installed = false;
    for (auto &dir : data_dirs())
      if (file_exists(dir + "/themes/" + own + "/gtk-3.0/gtk.css")) installed = true;
    t.gtk_theme = installed ? own : t.dark ? "Adwaita-dark" : "Adwaita";
  }
  // fl-wm's title bars (compositor/config.c), or wm.ini [appearance]
  if (t.high_contrast) {
    t.headerbar = t.headerbar_backdrop = t.window;
    t.headerbar_fg = t.headerbar_backdrop_fg = t.text;
  } else if (t.dark) {
    t.headerbar = "#2b2d31"; t.headerbar_fg = "#ffffff";
    t.headerbar_backdrop = "#1e1f22"; t.headerbar_backdrop_fg = "#8a8f98";
  } else {
    t.headerbar = "#f2f3f5"; t.headerbar_fg = "#222428";
    t.headerbar_backdrop = "#e3e5e8"; t.headerbar_backdrop_fg = "#8a8f98";
  }
  if (wm) {
    auto color = [&](const char *key, std::string &out) {
      std::string v = lower(trim(wm->get("appearance", key)));
      if (valid_hex(v)) out = v;
    };
    if (!t.high_contrast) {
      color("active_title", t.headerbar);
      color("active_text", t.headerbar_fg);
      color("inactive_title", t.headerbar_backdrop);
      color("inactive_text", t.headerbar_backdrop_fg);
    }
    t.cursor_theme = trim(wm->get("cursor", "theme"));
    if (t.cursor_theme.empty()) t.cursor_theme = default_cursor_theme();
    t.cursor_size = wm->get_int("cursor", "size", 24);
    if (t.cursor_size < 8 || t.cursor_size > 256) t.cursor_size = 24;
  }
  t.icon_theme = effective_icon_theme(d, nullptr);
  t.font = trim(d.get(A, "Font", "Sans"));
  if (t.font.empty()) t.font = "Sans";
  t.mono_font = trim(d.get(A, "MonoFont", "Monospace"));
  if (t.mono_font.empty()) t.mono_font = "Monospace";
  double scale = d.get_double(A, "TextScale", 1.0);
  if (scale < 1.0 || scale > 2.0) scale = 1.0;
  t.text_scale = scale;
  // FLTK sizes are pixels at 96 dpi; GTK and Qt want points
  t.font_pt = std::max(6, (int)std::lround(d.get_int(A, "FontSize", 14) * 0.75 * scale));
  t.font_pt_unscaled = std::max(6, (int)std::lround(d.get_int(A, "FontSize", 14) * 0.75));
  t.mono_pt = std::max(6, (int)std::lround(d.get_int(A, "MonoFontSize", 14) * 0.75));
  return t;
}

namespace {
// The desktop's window, view, title bar, menu and tooltip colours over
// Adwaita's own (high contrast: the HighContrast theme has them already).
// Buttons keep Adwaita's look.
std::string gtk_palette_css(const ToolkitTheme &t, int gtk_major) {
  const std::string &W = t.window, &B = t.base, &T = t.text, &D = t.text_dim, &L = t.border;
  std::string tip = t.dark ? "#101012" : "#303236";
  std::string side = mix(W, B, 0.5), card = t.dark ? mix(B, W, 0.6) : B;
  std::string s;
  if (gtk_major >= 4) {
    // libadwaita: named colours before 1.6, CSS variables from 1.6 on
    const std::pair<const char *, std::string> named[] = {
        {"window_bg_color", W},          {"window_fg_color", T},
        {"view_bg_color", B},            {"view_fg_color", T},
        {"headerbar_bg_color", t.headerbar}, {"headerbar_fg_color", t.headerbar_fg},
        {"headerbar_backdrop_color", t.headerbar_backdrop}, {"headerbar_border_color", t.headerbar_fg},
        {"sidebar_bg_color", side},      {"sidebar_fg_color", T},
        {"sidebar_backdrop_color", side}, {"secondary_sidebar_bg_color", side},
        {"card_bg_color", card},         {"card_fg_color", T},
        {"dialog_bg_color", W},          {"dialog_fg_color", T},
        {"popover_bg_color", B},         {"popover_fg_color", T},
        {"thumbnail_bg_color", B},       {"thumbnail_fg_color", T},
    };
    std::string vars;
    for (auto &n : named) {
      s += std::string("@define-color ") + n.first + " " + n.second + ";\n";
      std::string v = n.first;
      std::replace(v.begin(), v.end(), '_', '-');
      vars += " --" + v + ": " + n.second + ";";
    }
    s += ":root {" + vars + " }\n";
    return s;
  }
  // GTK 3: the names GTK and applications (Firefox, Chrome, LibreOffice) look
  // up, then Adwaita's rules, which use literal colours
  s += "@define-color theme_bg_color " + W + ";\n";
  s += "@define-color theme_fg_color " + T + ";\n";
  s += "@define-color theme_base_color " + B + ";\n";
  s += "@define-color theme_text_color " + T + ";\n";
  s += "@define-color theme_unfocused_bg_color " + W + ";\n";
  s += "@define-color theme_unfocused_fg_color " + T + ";\n";
  s += "@define-color theme_unfocused_base_color " + B + ";\n";
  s += "@define-color theme_unfocused_text_color " + T + ";\n";
  s += "@define-color insensitive_fg_color " + D + ";\n";
  s += "@define-color unfocused_insensitive_color " + D + ";\n";
  s += "@define-color borders " + L + ";\n";
  s += "@define-color unfocused_borders " + L + ";\n";
  s += ".background, .background:backdrop { background-color: " + W + "; color: " + T + "; }\n";
  s += ".view, iconview, .view text, iconview text, textview text, treeview.view, list,\n"
       ".view:backdrop, iconview:backdrop, textview text:backdrop, treeview.view:backdrop, list:backdrop {\n"
       "  background-color: " + B + "; color: " + T + "; }\n";
  s += "treeview.view header button, treeview.view header button:backdrop {\n"
       "  background-color: " + B + "; background-image: none; color: " + D + "; border-color: " + L + "; }\n";
  s += "entry, entry:backdrop, spinbutton:not(.vertical), spinbutton:not(.vertical):backdrop {\n"
       "  background-color: " + B + "; color: " + T + "; border-color: " + L + "; }\n";
  s += "frame > border, .frame, scrolledwindow > overshoot, separator { border-color: " + L + "; }\n";
  s += "separator { background-color: " + L + "; }\n";
  // header bars: the colours of fl-wm's title bars
  s += "headerbar, .titlebar:not(headerbar), window.csd > .titlebar:not(headerbar) {\n"
       "  background: " + t.headerbar + " none; color: " + t.headerbar_fg + "; border-color: " +
       mix(t.headerbar, t.headerbar_fg, 0.2) + "; box-shadow: none; }\n";
  s += "headerbar:backdrop, .titlebar:not(headerbar):backdrop {\n"
       "  background: " + t.headerbar_backdrop + " none; color: " + t.headerbar_backdrop_fg + "; }\n";
  s += "headerbar .title, .titlebar .title { color: " + t.headerbar_fg + "; }\n";
  s += "headerbar .subtitle, .titlebar .subtitle { color: " + mix(t.headerbar_fg, t.headerbar, 0.35) + "; }\n";
  s += "headerbar:backdrop .title, .titlebar:backdrop .title { color: " + t.headerbar_backdrop_fg + "; }\n";
  s += "menubar, .menubar { background-color: " + W + "; color: " + T + "; }\n";
  s += "menu, .menu, .context-menu, popover.background, popover.menu {\n"
       "  background-color: " + B + "; color: " + T + "; border-color: " + L + "; }\n";
  s += "menu menuitem, .menu menuitem { color: " + T + "; }\n";
  s += "menu menuitem:disabled, .menu menuitem:disabled { color: " + D + "; }\n";
  s += "menu separator, .menu separator { background-color: " + L + "; }\n";
  s += "tooltip, tooltip.background { background-color: " + tip + "; color: #ffffff; }\n";
  s += "tooltip * { color: #ffffff; }\n";
  s += "notebook > header, notebook > header:backdrop { background-color: " + mix(W, L, 0.3) +
       "; border-color: " + L + "; }\n";
  s += "notebook > header > tabs > tab { color: " + D + "; }\n";
  s += "notebook > header > tabs > tab:checked { color: " + T + "; }\n";
  s += "notebook > stack:not(:only-child), notebook > stack:not(:only-child):backdrop { background-color: " +
       B + "; }\n";
  s += ".sidebar, .sidebar:backdrop, stacksidebar.sidebar row, placessidebar row {\n"
       "  background-color: " + side + "; }\n";
  s += "statusbar, actionbar, searchbar, .inline-toolbar, toolbar, .toolbar { background-color: " + W + "; }\n";
  s += "scrollbar, scrollbar:backdrop { background-color: " + mix(B, W, 0.5) + "; border-color: " + L + "; }\n";
  s += "scrollbar slider { background-color: " + mix(T, B, 0.55) + "; }\n";
  s += "scrollbar slider:hover { background-color: " + mix(T, B, 0.4) + "; }\n";
  s += "label:disabled, entry:disabled { color: " + D + "; }\n";
  return s;
}
} // namespace

std::string gtk_accent_css(const ToolkitTheme &t, int gtk_major) {
  std::string a = t.accent, f = t.accent_fg;
  std::string s = std::string(kBegin) + "\n";
  // first, so the accent rules below win where both match
  if (!t.high_contrast) s += gtk_palette_css(t, gtk_major);
  s += "@define-color accent_bg_color " + a + ";\n";
  s += "@define-color accent_color " + (t.dark ? mix(a, "#ffffff", 0.25) : mix(a, "#000000", 0.1)) + ";\n";
  s += "@define-color accent_fg_color " + f + ";\n";
  if (gtk_major >= 4) {
    // libadwaita 1.6 and later: the CSS variables
    s += ":root { --accent-bg-color: " + a + "; --accent-fg-color: " + f + "; --accent-color: " +
         (t.dark ? mix(a, "#ffffff", 0.25) : mix(a, "#000000", 0.1)) + "; }\n";
  } else {
    // GTK 3's Adwaita has the blue built in: name the parts that use it
    s += "@define-color theme_selected_bg_color " + a + ";\n";
    s += "@define-color theme_selected_fg_color " + f + ";\n";
    s += "@define-color selected_bg_color " + a + ";\n";
    s += "@define-color selected_fg_color " + f + ";\n";
    s += "selection, *:selected, *:selected:focus, .view:selected, iconview:selected,\n"
         "treeview.view:selected, row:selected, flowboxchild:selected, calendar:selected,\n"
         "textview text selection, entry selection, label selection, spinbutton selection {\n"
         "  background-color: " + a + "; color: " + f + "; }\n";
    s += "check:checked, radio:checked, check:indeterminate, radio:indeterminate {\n"
         "  background-image: image(" + a + "); border-color: " + mix(a, "#000000", 0.2) + "; color: " + f + "; }\n";
    s += "switch:checked { background-image: image(" + a + "); border-color: " + mix(a, "#000000", 0.2) + "; }\n";
    s += "progressbar progress, scale highlight, levelbar block.filled {\n"
         "  background-image: image(" + a + "); background-color: " + a + "; border-color: " + mix(a, "#000000", 0.2) + "; }\n";
    s += "button.suggested-action, headerbar button.suggested-action {\n"
         "  background-image: image(" + a + "); border-color: " + mix(a, "#000000", 0.25) + "; color: " + f + "; }\n";
    s += "button.suggested-action:hover { background-image: image(" + mix(a, "#ffffff", 0.1) + "); }\n";
    s += "button.suggested-action:active, button.suggested-action:checked { background-image: image(" + mix(a, "#000000", 0.15) + "); }\n";
    s += "entry:focus, spinbutton:focus:not(.vertical), textview:focus { border-color: " + a +
         "; box-shadow: inset 0 0 0 1px " + a + "; }\n";
    s += "notebook > header > tabs > tab:checked { box-shadow: inset 0 -3px " + a + "; }\n";
    s += "notebook > header.top > tabs > tab:checked { box-shadow: inset 0 -3px " + a + "; }\n";
    s += "*:link, button.link > label { color: " + (t.dark ? mix(a, "#ffffff", 0.3) : a) + "; }\n";
    s += "stackswitcher button:checked, button.toggle:checked { box-shadow: inset 0 -2px " + a + "; }\n";
    // menus: Adwaita paints the item under the pointer in its own blue
    s += "menu menuitem:hover, .menu menuitem:hover, .context-menu menuitem:hover,\n"
         "combobox window menu menuitem:hover, popover.menu modelbutton:hover,\n"
         "popover.menu modelbutton.flat:hover, popover modelbutton.flat:hover {\n"
         "  background-color: " + a + "; background-image: none; color: " + f + "; }\n";
    s += "menu menuitem:hover accelerator, menu menuitem:hover arrow, menu menuitem:hover check,\n"
         "menu menuitem:hover radio, .menu menuitem:hover accelerator, .menu menuitem:hover arrow,\n"
         "popover modelbutton.flat:hover accelerator, popover modelbutton.flat:hover arrow { color: " + f + "; }\n";
    s += "menubar > menuitem:hover { box-shadow: inset 0 -3px " + a + "; color: " +
         (t.dark ? mix(a, "#ffffff", 0.3) : a) + "; }\n";
  }
  if (gtk_major >= 4) {
    // GTK 4 and libadwaita: popover menus hover in grey, the menubar in GTK's blue
    s += "popover.menu modelbutton:hover, popover.menu modelbutton:selected,\n"
         "popover.menu menuitem:hover, popover.menu menuitem:selected {\n"
         "  background-color: " + a + "; color: " + f + "; }\n";
    s += "popover.menu modelbutton:hover accelerator, popover.menu modelbutton:selected accelerator,\n"
         "popover.menu modelbutton:hover arrow, popover.menu modelbutton:selected arrow,\n"
         "popover.menu modelbutton:hover check, popover.menu modelbutton:selected check,\n"
         "popover.menu modelbutton:hover radio, popover.menu modelbutton:selected radio { color: " + f + "; }\n";
    s += "menubar > item:hover, menubar > item:selected { box-shadow: inset 0 -3px " + a + "; }\n";
  }
  s += kEnd;
  s += "\n";
  return s;
}

std::string replace_marked_block(const std::string &css, const std::string &block) {
  size_t b = css.find(kBegin);
  if (b != std::string::npos) {
    size_t e = css.find(kEnd, b);
    if (e != std::string::npos) {
      e += strlen(kEnd);
      if (e < css.size() && css[e] == '\n') e++;
      return css.substr(0, b) + block + css.substr(e);
    }
  }
  // new: first, so the user's own rules after it still win
  return block + (css.empty() || css[0] == '\n' ? "" : "\n") + css;
}

std::string qtct_color_scheme(const ToolkitTheme &t, int qt_major) {
  // QPalette::ColorRole order: WindowText, Button, Light, Midlight, Dark,
  // Mid, Text, BrightText, ButtonText, Base, Window, Shadow, Highlight,
  // HighlightedText, Link, LinkVisited, AlternateBase, NoRole, ToolTipBase,
  // ToolTipText, PlaceholderText (, Accent in Qt 6.6)
  auto row = [&](bool disabled) {
    std::string fg = disabled ? t.text_dim : t.text;
    std::string light = mix(t.button, "#ffffff", 0.6), mid = mix(t.button, t.border, 0.5);
    std::string link = t.dark ? mix(t.accent, "#ffffff", 0.3) : t.accent;
    std::vector<std::string> v = {
        fg, t.button, light, mix(t.button, light, 0.5), t.border, mid,
        fg, "#ffffff", fg, t.base, t.window, t.dark ? "#000000" : "#767676",
        disabled ? mix(t.accent, t.window, 0.5) : t.accent, t.accent_fg,
        link, mix(link, "#800080", 0.4), mix(t.base, t.window, 0.5), "#000000",
        t.dark ? "#101012" : "#303236", "#ffffff", t.text_dim};
    if (qt_major >= 6) v.push_back(t.accent);
    std::string s;
    for (size_t i = 0; i < v.size(); i++) s += (i ? ", " : "") + std::string("#ff") + v[i].substr(1);
    return s;
  };
  return "# written from Settings > Appearance (fldesktop)\n[ColorScheme]\nactive_colors=" + row(false) +
         "\ninactive_colors=" + row(false) + "\ndisabled_colors=" + row(true) + "\n";
}

namespace {
bool write_if_changed(const std::string &path, const std::string &data) {
  std::string old;
  if (read_file(path, old) && old == data) return true;
  mkdir_p(dirname(path));
  std::string tmp = path + ".fld-new";
  if (!write_file(tmp, data)) return false;
  return rename(tmp.c_str(), path.c_str()) == 0;
}

bool merge_ini(const std::string &path, const std::string &group,
               const std::vector<std::pair<std::string, std::string>> &kv) {
  Ini ini;
  ini.load(path);
  for (auto &p : kv)
    if (!p.second.empty()) ini.set(group, p.first, p.second);
  return write_if_changed(path, ini.to_string());
}
} // namespace

namespace {
// "#3584e4" -> "53,132,228", how kdeglobals writes colours
std::string kde_rgb(const std::string &hex) {
  unsigned v = (unsigned)strtoul(hex.c_str() + 1, nullptr, 16);
  return std::to_string((v >> 16) & 255) + "," + std::to_string((v >> 8) & 255) + "," + std::to_string(v & 255);
}
} // namespace

std::string kdeglobals_colors(const std::string &existing, const ToolkitTheme &t) {
  Ini ini;
  if (!trim(existing).empty()) ini.parse(existing); // a new file starts without blank lines
  std::string scheme = ini.get("General", "ColorScheme");
  if (!scheme.empty() && scheme != "FLDesktop") return existing; // the user's own (Plasma) scheme
  std::string link = t.dark ? mix(t.accent, "#ffffff", 0.3) : t.accent;
  auto group = [&](const std::string &g, const std::string &bg, const std::string &alt, const std::string &fg,
                   const std::string &fg_dim) {
    std::string n = "Colors:" + g;
    ini.set(n, "BackgroundNormal", kde_rgb(bg));
    ini.set(n, "BackgroundAlternate", kde_rgb(alt));
    ini.set(n, "ForegroundNormal", kde_rgb(fg));
    ini.set(n, "ForegroundInactive", kde_rgb(fg_dim));
    ini.set(n, "ForegroundActive", kde_rgb(g == "Selection" ? fg : t.accent));
    ini.set(n, "ForegroundLink", kde_rgb(g == "Selection" ? fg : link));
    ini.set(n, "ForegroundVisited", kde_rgb(g == "Selection" ? fg : mix(link, "#800080", 0.4)));
    ini.set(n, "ForegroundNegative", kde_rgb(t.dark ? "#ff7b63" : "#c01c28"));
    ini.set(n, "ForegroundNeutral", kde_rgb(t.dark ? "#f8b74a" : "#b55c00"));
    ini.set(n, "ForegroundPositive", kde_rgb(t.dark ? "#57e389" : "#1b7b3f"));
    // the item under the pointer and the focused one: the accent
    ini.set(n, "DecorationFocus", kde_rgb(t.accent));
    ini.set(n, "DecorationHover", kde_rgb(t.accent));
  };
  group("Window", t.window, mix(t.window, t.border, 0.3), t.text, t.text_dim);
  group("View", t.base, mix(t.base, t.window, 0.5), t.text, t.text_dim);
  group("Button", t.button, mix(t.button, t.border, 0.3), t.text, t.text_dim);
  group("Header", t.window, mix(t.window, t.border, 0.3), t.text, t.text_dim);
  group("Selection", t.accent, mix(t.accent, t.base, 0.3), t.accent_fg, t.accent_fg);
  std::string tip = t.dark ? "#101012" : "#303236";
  group("Tooltip", tip, tip, "#ffffff", "#c0c0c0");
  group("Complementary", "#2a2c30", "#34363b", "#f0f0f0", "#a0a3a8");
  ini.set("General", "ColorScheme", "FLDesktop");
  ini.set("General", "AccentColor", kde_rgb(t.accent));
  ini.set("WM", "activeBackground", kde_rgb(t.window));
  ini.set("WM", "activeForeground", kde_rgb(t.text));
  ini.set("WM", "inactiveBackground", kde_rgb(t.window));
  ini.set("WM", "inactiveForeground", kde_rgb(t.text_dim));
  return ini.to_string();
}

std::string flatpak_theme_overrides(const std::string &overrides) {
  Ini ini;
  if (!trim(overrides).empty()) ini.parse(overrides);
  std::vector<std::string> fs;
  for (auto &f : split(ini.get("Context", "filesystems"), ';'))
    if (!f.empty()) fs.push_back(f);
  bool changed = false;
  for (const char *want : {"xdg-config/gtk-3.0", "xdg-config/gtk-4.0", "xdg-config/kdeglobals"}) {
    std::string w = want;
    bool present = false;
    // any mention, read-only or not, or the user's own "!" revocation, stays as it is
    for (auto &f : fs) {
      std::string bare = f[0] == '!' ? f.substr(1) : f;
      size_t colon = bare.find(':');
      if (colon != std::string::npos) bare.resize(colon);
      if (bare == w) present = true;
    }
    if (!present) {
      fs.push_back(w + ":ro");
      changed = true;
    }
  }
  if (changed) {
    std::string v;
    for (auto &f : fs) v += f + ";";
    ini.set("Context", "filesystems", v);
  }
  // Qt programs of the KDE runtime take the colours from kdeglobals only
  // with KDE's platform theme; where a runtime has none, Qt uses its next one
  if (!ini.has("Environment", "QT_QPA_PLATFORMTHEME")) {
    ini.set("Environment", "QT_QPA_PLATFORMTHEME", "kde");
    changed = true;
  }
  return changed ? ini.to_string() : overrides;
}

std::string gnome_accent_name(const std::string &hex) {
  // fldesktop's presets are GNOME's accent colours; graphite is GNOME's slate
  int i = nearest_accent(valid_hex(hex) ? hex : "#3584e4");
  if (i < 0 || i >= (int)accent_presets().size()) return "blue";
  std::string id = accent_presets()[i].id;
  return id == "graphite" ? "slate" : id;
}

#ifdef FLD_HAVE_GIO
namespace {
bool in_fldesktop_session() {
  for (auto &d : split(lower(getenv_or("XDG_CURRENT_DESKTOP", "")), ':'))
    if (d == "fldesktop") return true;
  return false;
}

// Sets one key when its schema is installed, it has the key, the value fits
// and differs; GVariant `v` is floating and always consumed
bool gsettings_set(GSettingsSchemaSource *src, const char *schema_id, const char *key, GVariant *v) {
  g_variant_ref_sink(v);
  bool wrote = false;
  GSettingsSchema *schema = g_settings_schema_source_lookup(src, schema_id, TRUE);
  if (schema && g_settings_schema_has_key(schema, key)) {
    GSettingsSchemaKey *k = g_settings_schema_get_key(schema, key);
    if (g_variant_is_of_type(v, g_settings_schema_key_get_value_type(k)) &&
        g_settings_schema_key_range_check(k, v)) {
      GSettings *gs = g_settings_new_full(schema, nullptr, nullptr);
      GVariant *cur = g_settings_get_value(gs, key);
      if (!g_variant_equal(cur, v)) wrote = g_settings_set_value(gs, key, v);
      g_variant_unref(cur);
      g_object_unref(gs);
    }
    g_settings_schema_key_unref(k);
  }
  if (schema) g_settings_schema_unref(schema);
  g_variant_unref(v);
  return wrote;
}
} // namespace
#endif

bool export_gsettings(const ToolkitTheme &t) {
#ifdef FLD_HAVE_GIO
  if (!in_fldesktop_session()) return false;
  GSettingsSchemaSource *src = g_settings_schema_source_get_default();
  if (!src) return false;
  // without dconf nothing would last beyond this process
  GSettingsBackend *be = g_settings_backend_get_default();
  bool memory = be && strcmp(G_OBJECT_TYPE_NAME(be), "GMemorySettingsBackend") == 0;
  if (be) g_object_unref(be);
  if (memory) return false;
  const char *I = "org.gnome.desktop.interface";
  std::string font = t.font + " " + std::to_string(t.font_pt_unscaled);
  std::string mono = t.mono_font + " " + std::to_string(t.mono_pt);
  bool wrote = false;
  wrote |= gsettings_set(src, I, "gtk-theme", g_variant_new_string(t.gtk_theme.c_str()));
  wrote |= gsettings_set(src, I, "color-scheme", g_variant_new_string(t.dark ? "prefer-dark" : "default"));
  wrote |= gsettings_set(src, I, "accent-color", g_variant_new_string(gnome_accent_name(t.accent).c_str()));
  if (!t.icon_theme.empty()) wrote |= gsettings_set(src, I, "icon-theme", g_variant_new_string(t.icon_theme.c_str()));
  if (!t.cursor_theme.empty())
    wrote |= gsettings_set(src, I, "cursor-theme", g_variant_new_string(t.cursor_theme.c_str()));
  if (t.cursor_size > 0) wrote |= gsettings_set(src, I, "cursor-size", g_variant_new_int32(t.cursor_size));
  wrote |= gsettings_set(src, I, "font-name", g_variant_new_string(font.c_str()));
  wrote |= gsettings_set(src, I, "document-font-name", g_variant_new_string(font.c_str()));
  wrote |= gsettings_set(src, I, "monospace-font-name", g_variant_new_string(mono.c_str()));
  wrote |= gsettings_set(src, I, "text-scaling-factor", g_variant_new_double(t.text_scale));
  wrote |= gsettings_set(src, "org.gnome.desktop.wm.preferences", "button-layout",
                         g_variant_new_string(t.button_layout.c_str()));
  wrote |= gsettings_set(src, "org.gnome.desktop.a11y.interface", "high-contrast",
                         g_variant_new_boolean(t.high_contrast));
  if (wrote) g_settings_sync();
  return wrote;
#else
  (void)t;
  return false;
#endif
}

namespace {
// Chrome's SingletonLock is a symlink to "<host>-<pid>" while it runs
bool chrome_running(const std::string &user_data_dir) {
  char target[512];
  ssize_t n = readlink((user_data_dir + "/SingletonLock").c_str(), target, sizeof target - 1);
  if (n <= 0) return false;
  target[n] = 0;
  std::string t = target;
  size_t dash = t.rfind('-');
  if (dash == std::string::npos) return true; // unknown format: be careful
  char host[256] = "";
  gethostname(host, sizeof host - 1);
  if (t.substr(0, dash) != host) return true; // another computer's (shared home)
  long pid = strtol(t.c_str() + dash + 1, nullptr, 10);
  if (pid <= 0) return true;
  return kill((pid_t)pid, 0) == 0 || errno == EPERM;
}

// A minimal JSON walker for Chrome's Preferences, so the change is an
// insertion and every other byte (number formats included: Chrome tells 5
// from 5.0) stays as Chrome wrote it.
size_t json_skip_ws(const std::string &t, size_t i) {
  while (i < t.size() && isspace((unsigned char)t[i])) i++;
  return i;
}

// the end of the string starting at t[i] == '"' (after the closing quote)
size_t json_skip_string(const std::string &t, size_t i) {
  for (i++; i < t.size(); i++) {
    if (t[i] == '\\') i++;
    else if (t[i] == '"') return i + 1;
  }
  return std::string::npos;
}

// the end of the value starting at t[i]
size_t json_skip_value(const std::string &t, size_t i) {
  if (i >= t.size()) return std::string::npos;
  if (t[i] == '"') return json_skip_string(t, i);
  if (t[i] != '{' && t[i] != '[') {
    while (i < t.size() && t[i] != ',' && t[i] != '}' && t[i] != ']' && !isspace((unsigned char)t[i])) i++;
    return i;
  }
  int depth = 0;
  for (; i < t.size(); i++) {
    char c = t[i];
    if (c == '"') {
      i = json_skip_string(t, i);
      if (i == std::string::npos) return i;
      i--;
    } else if (c == '{' || c == '[') {
      depth++;
    } else if (c == '}' || c == ']') {
      if (--depth == 0) return i + 1;
    }
  }
  return std::string::npos;
}

// In the object whose '{' is at t[open]: the position of `key`'s value, or npos
size_t json_member(const std::string &t, size_t open, const std::string &key) {
  size_t i = json_skip_ws(t, open + 1);
  while (i < t.size() && t[i] == '"') {
    size_t e = json_skip_string(t, i);
    if (e == std::string::npos) return e;
    std::string k = t.substr(i + 1, e - i - 2);
    i = json_skip_ws(t, e);
    if (i >= t.size() || t[i] != ':') return std::string::npos;
    i = json_skip_ws(t, i + 1);
    if (k == key) return i;
    i = json_skip_ws(t, json_skip_value(t, i));
    if (i < t.size() && t[i] == ',') i = json_skip_ws(t, i + 1);
  }
  return std::string::npos;
}

// Inserts `member` ("\"key\":value") first into the object at t[open]
void json_insert_first(std::string &t, size_t open, const std::string &member) {
  size_t next = json_skip_ws(t, open + 1);
  bool empty = next < t.size() && t[next] == '}';
  t.insert(open + 1, empty ? member : member + ",");
}

// Preferences with extensions.theme.system_theme = 1, or "" when the user
// chose a mode or a theme of their own (or the text isn't what we expect)
std::string chrome_prefs_with_gtk(const std::string &text) {
  Json prefs;
  if (!Json::parse(text, prefs) || !prefs.is_object()) return "";
  const Json &theme = prefs["extensions"]["theme"];
  if (theme.has("system_theme")) return ""; // a mode chosen
  if (theme["id"].is_string() && !theme["id"].as_string().empty()) return ""; // a theme
  std::string t = text;
  size_t root = json_skip_ws(t, 0);
  if (root >= t.size() || t[root] != '{') return "";
  size_t ext = json_member(t, root, "extensions");
  if (ext == std::string::npos) {
    json_insert_first(t, root, "\"extensions\":{\"theme\":{\"system_theme\":1}}");
  } else {
    if (t[ext] != '{') return "";
    size_t th = json_member(t, ext, "theme");
    if (th == std::string::npos) json_insert_first(t, ext, "\"theme\":{\"system_theme\":1}");
    else if (t[th] == '{') json_insert_first(t, th, "\"system_theme\":1"); // ui::SystemTheme::kGtk
    else return "";
  }
  // what came out must be what we meant
  Json check;
  if (!Json::parse(t, check) || check["extensions"]["theme"]["system_theme"].as_number() != 1) return "";
  return t;
}
} // namespace

int chrome_default_gtk_theme(const std::string &config_dir) {
  std::string dir = config_dir.empty() ? config_home() : config_dir;
  int changed = 0;
  for (const char *browser : {"google-chrome", "google-chrome-beta", "google-chrome-unstable", "chromium",
                              "BraveSoftware/Brave-Browser", "vivaldi", "microsoft-edge"}) {
    std::string udd = dir + "/" + browser;
    if (!is_dir(udd) || chrome_running(udd)) continue;
    for (auto &name : list_dir(udd)) {
      if (name != "Default" && !starts_with(name, "Profile ")) continue;
      std::string path = udd + "/" + name + "/Preferences", text;
      if (!read_file(path, text)) continue;
      std::string out = chrome_prefs_with_gtk(text);
      if (out.empty()) continue;
      struct stat st;
      bool have_mode = stat(path.c_str(), &st) == 0;
      std::string tmp = path + ".fld-new";
      if (!write_file(tmp, out)) continue;
      if (have_mode) chmod(tmp.c_str(), st.st_mode & 07777);
      if (rename(tmp.c_str(), path.c_str()) == 0) changed++;
      else unlink(tmp.c_str());
    }
  }
  return changed;
}

bool export_toolkit_theme(const Ini &desktop, const std::string &config_dir, const std::string &data_dir,
                          const Ini *wm) {
  if (!desktop.get_bool("Appearance", "ToolkitColors", true)) return false;
  std::string dir = config_dir.empty() ? config_home() : config_dir;
  // the title bar colours and the cursor; a test that names config_dir
  // passes its own wm.ini (or none)
  Ini wm_file;
  if (!wm && config_dir.empty()) {
    wm_file.load(wm_config_path());
    wm = &wm_file;
  }
  ToolkitTheme t = toolkit_theme_from(desktop, wm);
  bool ok = true;
  std::string font = t.font + " " + std::to_string(t.font_pt);
  std::string cursor_size = t.cursor_size > 0 ? std::to_string(t.cursor_size) : "";

  // GTK 3
  ok &= merge_ini(dir + "/gtk-3.0/settings.ini", "Settings",
                  {{"gtk-application-prefer-dark-theme", t.dark ? "1" : "0"},
                   {"gtk-theme-name", t.gtk_theme},
                   {"gtk-icon-theme-name", t.icon_theme},
                   {"gtk-cursor-theme-name", t.cursor_theme},
                   {"gtk-cursor-theme-size", cursor_size},
                   {"gtk-decoration-layout", t.button_layout},
                   {"gtk-font-name", font}});
  for (int major : {3, 4}) {
    std::string path = dir + "/gtk-" + std::to_string(major) + ".0/gtk.css", css;
    read_file(path, css);
    ok &= write_if_changed(path, replace_marked_block(css, gtk_accent_css(t, major)));
  }
  // GTK 4: libadwaita takes light/dark from the portal and complains about
  // gtk-application-prefer-dark-theme, so only icons and the font here
  ok &= merge_ini(dir + "/gtk-4.0/settings.ini", "Settings",
                  {{"gtk-icon-theme-name", t.icon_theme},
                   {"gtk-cursor-theme-name", t.cursor_theme},
                   {"gtk-cursor-theme-size", cursor_size},
                   {"gtk-decoration-layout", t.button_layout},
                   {"gtk-font-name", font}});

  // Qt through qt5ct / qt6ct
  for (int major : {5, 6}) {
    std::string base = dir + "/qt" + std::to_string(major) + "ct";
    std::string scheme = base + "/colors/fldesktop.conf";
    ok &= write_if_changed(scheme, qtct_color_scheme(t, major));
    std::string conf = base + "/qt" + std::to_string(major) + "ct.conf";
    Ini q;
    bool exists = q.load(conf);
    std::string cur = q.get("Appearance", "color_scheme_path", "");
    // the user's own qtNct setup stays as it is
    if (exists && !cur.empty() && cur != scheme) continue;
    if (exists && cur.empty() && q.has("Appearance", "custom_palette")) continue;
    q.set("Appearance", "color_scheme_path", scheme);
    q.set("Appearance", "custom_palette", "true");
    if (!t.icon_theme.empty()) q.set("Appearance", "icon_theme", t.icon_theme);
    if (!q.has("Appearance", "style")) q.set("Appearance", "style", "Fusion");
    ok &= write_if_changed(conf, q.to_string());
  }

  // KDE's colour file: Qt programs with KDE's platform theme (those of
  // Flatpak's KDE runtime) take the accent from it
  {
    std::string path = dir + "/kdeglobals", text;
    read_file(path, text);
    std::string out = kdeglobals_colors(text, t);
    if (out != text) ok &= write_if_changed(path, out);
  }

  // Flatpak: sandboxed GTK programs can't see ~/.config/gtk-*; a read-only
  // grant for every app (what `flatpak override --user --filesystem=` writes
  // to "global") lets them read the accent from gtk.css too. A test that
  // only names config_dir leaves the real data dir alone.
  std::string data = !data_dir.empty() ? data_dir : config_dir.empty() ? data_home() : "";
  if (!data.empty() && (is_dir(data + "/flatpak") || !which("flatpak").empty())) {
    std::string path = data + "/flatpak/overrides/global", text;
    read_file(path, text);
    ok &= write_if_changed(path, flatpak_theme_overrides(text));
  }

  // GTK 3 under Wayland takes these from GSettings, not settings.ini: host
  // Firefox, Chrome and LibreOffice would otherwise stay Adwaita light
  if (config_dir.empty()) {
    export_gsettings(t);
    // Chrome and Chromium: their GTK mode, unless the user chose
    chrome_default_gtk_theme();
  }
  return ok;
}

bool export_toolkit_theme() {
  Ini d;
  d.load(desktop_config_path());
  return export_toolkit_theme(d);
}

} // namespace fld
