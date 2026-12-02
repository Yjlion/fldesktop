// fl-fltk-run: the desktop's look as FLTK switches
#include <cmath>
#include <set>
#include <string>

#include "fltk_run_util.h"
#include "test.h"

using namespace fltkrun;

int main() {
  CHECK_EQ(builtin_scheme("gtk+"), std::string("gtk+"));
  CHECK_EQ(builtin_scheme("oxy"), std::string("oxy"));
  CHECK_EQ(builtin_scheme("fld-flat"), std::string("gleam"));
  CHECK_EQ(builtin_scheme("fld-rounded"), std::string("gtk+"));
  CHECK_EQ(builtin_scheme("fld-classic"), std::string("base"));
  CHECK_EQ(builtin_scheme("none"), std::string("base"));
  CHECK_EQ(hex(0x1a2b3c00u), std::string("#1a2b3c"));
  CHECK_EQ(hex(0xffffff00u), std::string("#ffffff"));
  auto a = theme_args("fld-flat", 0x20202000u, 0x10101000u, 0xeeeeee00u);
  CHECK_EQ(a.size(), size_t(8));
  CHECK_EQ(a[0], std::string("-scheme"));
  CHECK_EQ(a[1], std::string("gleam"));
  CHECK_EQ(a[3], std::string("#202020"));
  CHECK_EQ(a[5], std::string("#101010"));
  CHECK_EQ(a[7], std::string("#eeeeee"));
  // Arch: /usr/bin/blocks; Debian: /usr/games/flblocks, maybe not on PATH
  std::set<std::string> arch{"blocks"}, debian_path{"flblocks"}, debian{"/usr/games/flblocks"}, none;
  auto in = [](std::set<std::string> &s) { return [&s](const std::string &c) { return s.count(c) > 0; }; };
  CHECK_EQ(resolve_program("blocks", in(arch)), std::string("blocks"));
  CHECK_EQ(resolve_program("blocks", in(debian_path)), std::string("flblocks"));
  CHECK_EQ(resolve_program("blocks", in(debian)), std::string("/usr/games/flblocks"));
  CHECK_EQ(resolve_program("blocks", in(none)), std::string("blocks"));
  CHECK_EQ(resolve_program("/opt/x/blocks", in(none)), std::string("/opt/x/blocks"));
  CHECK_EQ(resolve_program("flblocks", in(debian_path)), std::string("flblocks"));
  return test_result("fltk-run");
}
