// fl-fltk-run: starts a program built with plain FLTK (FLTK's games: blocks,
// checkers, sudoku) in the desktop's colours and widget style.
//
//   fl-fltk-run PROGRAM [ARGS...]
//
// FLTK programs understand -scheme, -bg, -bg2 and -fg; this reads the
// desktop's appearance the way fldesktop's own programs do (fld::init_app)
// and passes it on that way, plus FLTK_SCHEME for programs that pick their
// scheme without taking switches. Colours a program draws itself (a game's
// board) stay its own.
#include <FL/Fl.H>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "fld/styles.h"
#include "fld/theme.h"
#include "fld/util.h"
#include "fltk_run_util.h"

int main(int argc, char **argv) {
  if (argc < 2 || !strcmp(argv[1], "--help") || !strcmp(argv[1], "-h")) {
    fprintf(argc < 2 ? stderr : stdout,
            "usage: fl-fltk-run PROGRAM [ARGS...]\n"
            "Starts an FLTK program in the desktop's colours and widget style.\n");
    return argc < 2 ? 2 : 0;
  }
  fld::init_app("fl-fltk-run", 1, argv); // the palette and style, no window
  std::string scheme = fltkrun::builtin_scheme(fld::current_style());
  std::vector<std::string> args{
      fltkrun::resolve_program(argv[1], [](const std::string &c) { return !fld::which(c).empty(); })};
  for (auto &a : fltkrun::theme_args(fld::current_style(), Fl::get_color(FL_BACKGROUND_COLOR),
                                     Fl::get_color(FL_BACKGROUND2_COLOR), Fl::get_color(FL_FOREGROUND_COLOR)))
    args.push_back(a);
  for (int i = 2; i < argc; i++) args.push_back(argv[i]); // the caller's own switches win
  setenv("FLTK_SCHEME", scheme.c_str(), 1);
  std::vector<char *> cargv;
  for (auto &a : args) cargv.push_back(const_cast<char *>(a.c_str()));
  cargv.push_back(nullptr);
  execvp(cargv[0], cargv.data());
  fprintf(stderr, "fl-fltk-run: %s: %s\n", argv[1], strerror(errno));
  return 127;
}
