// fl-dillo: the desktop's look as dillorc settings (unit tested)
//
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "fld/toolkit_theme.h"

namespace dillotheme {

// a and b mixed: t = 0 gives a, 1 gives b ("#rrggbb")
inline std::string mix(const std::string &a, const std::string &b, double t) {
  unsigned x = (unsigned)strtoul(a.c_str() + 1, nullptr, 16), y = (unsigned)strtoul(b.c_str() + 1, nullptr, 16);
  int c[3];
  for (int i = 0; i < 3; i++) {
    int sh = 16 - 8 * i;
    c[i] = (int)std::lround(((x >> sh) & 255) * (1 - t) + ((y >> sh) & 255) * t);
  }
  char buf[8];
  snprintf(buf, sizeof buf, "#%02x%02x%02x", c[0], c[1], c[2]);
  return buf;
}

// Dillo's UI colours, widget scheme and interface font. The accent marks the
// selection and the current tab, as in fldesktop's own programs.
inline std::string theme_rc(const fld::ToolkitTheme &t, const std::string &scheme) {
  std::string s = "# written by fl-dillo from the desktop's appearance; ~/.dillo/dillorc wins\n";
  s += "theme=" + scheme + "\n";
  s += "ui_fg_color=" + t.text + "\n";
  s += "ui_main_bg_color=" + t.window + "\n";
  s += "ui_text_bg_color=" + t.base + "\n";
  s += "ui_selection_color=" + t.accent + "\n";
  s += "ui_button_highlight_color=" + mix(t.window, t.accent, 0.2) + "\n";
  s += "ui_tab_active_bg_color=" + t.accent + "\n";
  s += "ui_tab_active_fg_color=" + t.accent_fg + "\n";
  s += "ui_tab_bg_color=" + t.window + "\n";
  s += "ui_tab_fg_color=" + t.text + "\n";
  s += "bg_color=0xffffff\n"; // pages without a background of their own: white, as elsewhere
  if (!t.font.empty()) s += "font_sans_serif=" + t.font + "\n";
  return s;
}

} // namespace dillotheme
