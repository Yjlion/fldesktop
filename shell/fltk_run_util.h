// fl-fltk-run: the desktop's look as the command-line switches every FLTK
// program understands (unit tested)
#pragma once
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace fltkrun {

// fldesktop's widget style as one of FLTK's built-in schemes: a program
// built against plain FLTK knows only those
inline std::string builtin_scheme(const std::string &style) {
  if (style == "gtk+" || style == "gleam" || style == "plastic" || style == "oxy") return style;
  if (style == "fld-flat") return "gleam";
  if (style == "fld-rounded") return "gtk+";
  return "base"; // "none", "fld-classic": FLTK's classic bevel
}

// FLTK's colour form, 0xRRGGBB00, as "#rrggbb"
inline std::string hex(unsigned c) {
  char b[8];
  snprintf(b, sizeof b, "#%02x%02x%02x", (c >> 24) & 0xff, (c >> 16) & 0xff, (c >> 8) & 0xff);
  return b;
}

// The switches FLTK's Fl::args() reads (they work in programs that show
// their first window with show(argc, argv)).
inline std::vector<std::string> theme_args(const std::string &style, unsigned bg, unsigned bg2, unsigned fg) {
  return {"-scheme", builtin_scheme(style), "-bg", hex(bg), "-bg2", hex(bg2), "-fg", hex(fg)};
}

// The program to start for NAME. Distributions name FLTK's games
// differently: Arch ships /usr/bin/blocks, Debian /usr/games/flblocks (and
// /usr/games is not always on PATH). `found` says whether a command (a name
// looked up on PATH, or a path) can be run. A name with a '/' is taken as it
// is; when nothing matches, NAME is returned so the error names it.
inline std::string resolve_program(const std::string &name, const std::function<bool(const std::string &)> &found) {
  if (name.empty() || name.find('/') != std::string::npos) return name;
  for (const std::string &c : {name, "fl" + name, "/usr/games/" + name, "/usr/games/fl" + name})
    if (found(c)) return c;
  return name;
}

} // namespace fltkrun
