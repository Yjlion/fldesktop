// fl-dillo: starts Dillo (fldesktop's build of it) in the desktop's colours,
// accent and widget style. They go to a dillorc fragment that Dillo reads
// before the user's own dillorc (DILLO_THEMERC, see patches/). The toolbar's
// icons come from the icon theme: copies in a folder Dillo reads
// (ui_icon_dir, patches/0002).
//
//   fl-dillo [DILLO ARGS...]
//
// SPDX-License-Identifier: GPL-2.0-or-later
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "dillo_theme.h"
#include "fld/icons.h"
#include "fld/ini.h"
#include "fld/styles.h"
#include "fld/theme.h"
#include "fld/toolkit_theme.h"
#include "fld/util.h"
#include "../../shell/fltk_run_util.h"

#ifndef FLD_DILLO_BIN
#define FLD_DILLO_BIN "dillo"
#endif

// copies the theme's toolbar icons into dir as <dillo name>.svg/.png; under
// a dark palette a one-colour SVG is drawn in the text colour, as in
// fldesktop's own programs. Returns how many it found.
static int write_icons(const std::string &dir, const fld::ToolkitTheme &t) {
  fld::mkdir_p(dir, 0700);
  int n = 0;
  for (const auto &ic : dillotheme::toolbar_icons()) {
    std::string src;
    for (const auto &name : ic.second)
      if (!(src = fld::icon_path(name, 24)).empty()) break;
    for (const char *ext : {".svg", ".png"}) unlink((dir + "/" + ic.first + ext).c_str());
    if (src.empty()) continue;
    bool svg = src.size() > 4 && src.compare(src.size() - 4, 4, ".svg") == 0;
    if (!svg && !(src.size() > 4 && src.compare(src.size() - 4, 4, ".png") == 0)) continue;
    std::string data;
    if (!fld::read_file(src, data)) continue;
    if (svg && fld::palette().dark && fld::svg_is_monochrome(data)) data = fld::recolor_symbolic_svg(data, t.text);
    if (fld::write_file(dir + "/" + ic.first + (svg ? ".svg" : ".png"), data)) n++;
  }
  return n;
}

int main(int argc, char **argv) {
  if (argc > 1 && (!strcmp(argv[1], "--fl-help"))) {
    printf("usage: fl-dillo [DILLO ARGS...]\nStarts Dillo in the desktop's colours and style.\n");
    return 0;
  }
  fld::init_look("fl-dillo"); // the widget style, no window
  fld::Ini desktop;
  desktop.load(fld::desktop_config_path());
  fld::ToolkitTheme t = fld::toolkit_theme_from(desktop);
  std::string rc = dillotheme::theme_rc(t, fltkrun::builtin_scheme(fld::current_style()));
  const char *run = getenv("XDG_RUNTIME_DIR");
  std::string dir = run && *run ? std::string(run) + "/fldesktop" : fld::cache_home() + "/fldesktop";
  fld::mkdir_p(dir, 0700);
  if (write_icons(dir + "/dillo-icons", t) > 0) rc += dillotheme::icon_dir_rc(dir + "/dillo-icons");
  std::string path = dir + "/dillorc";
  if (fld::write_file(path, rc)) setenv("DILLO_THEMERC", path.c_str(), 1);
  // the build's own Dillo; else one on PATH (a staged or uninstalled build)
  const char *bin = access(FLD_DILLO_BIN, X_OK) == 0 ? FLD_DILLO_BIN : "dillo";
  std::vector<char *> args{const_cast<char *>(bin)};
  for (int i = 1; i < argc; i++) args.push_back(argv[i]);
  args.push_back(nullptr);
  execvp(args[0], args.data());
  fprintf(stderr, "fl-dillo: %s: %s\n", bin, strerror(errno));
  return 127;
}
