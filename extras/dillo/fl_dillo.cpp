// fl-dillo: starts Dillo (fldesktop's build of it) in the desktop's colours,
// accent and widget style. They go to a dillorc fragment that Dillo reads
// before the user's own dillorc (DILLO_THEMERC, see patches/).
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
#include "fld/ini.h"
#include "fld/styles.h"
#include "fld/theme.h"
#include "fld/toolkit_theme.h"
#include "fld/util.h"
#include "../../shell/fltk_run_util.h"

#ifndef FLD_DILLO_BIN
#define FLD_DILLO_BIN "dillo"
#endif

int main(int argc, char **argv) {
  if (argc > 1 && (!strcmp(argv[1], "--fl-help"))) {
    printf("usage: fl-dillo [DILLO ARGS...]\nStarts Dillo in the desktop's colours and style.\n");
    return 0;
  }
  fld::init_app("fl-dillo", 1, argv); // the widget style, no window
  fld::Ini desktop;
  desktop.load(fld::desktop_config_path());
  fld::ToolkitTheme t = fld::toolkit_theme_from(desktop);
  std::string rc = dillotheme::theme_rc(t, fltkrun::builtin_scheme(fld::current_style()));
  const char *run = getenv("XDG_RUNTIME_DIR");
  std::string dir = run && *run ? std::string(run) + "/fldesktop" : fld::cache_home() + "/fldesktop";
  fld::mkdir_p(dir, 0700);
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
