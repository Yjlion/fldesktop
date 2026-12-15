// fl-dillo: the desktop's look as dillorc settings
#include <string>

#include "dillo_theme.h"
#include "fld/ini.h"
#include "test.h"

int main() {
  CHECK_EQ(dillotheme::mix("#000000", "#ffffff", 0.5), std::string("#808080"));
  CHECK_EQ(dillotheme::mix("#102030", "#102030", 0.3), std::string("#102030"));
  fld::Ini d;
  d.parse("[Appearance]\nTheme=dark\nAccent=#e01b24\nFont=Cantarell\n");
  fld::ToolkitTheme t = fld::toolkit_theme_from(d);
  std::string rc = dillotheme::theme_rc(t, "gleam");
  auto has = [&](const std::string &line) { return rc.find(line + "\n") != std::string::npos; };
  CHECK(has("theme=gleam"));
  // the accent: the selection and the current tab, with readable text on it
  CHECK(has("ui_selection_color=#e01b24"));
  CHECK(has("ui_tab_active_bg_color=#e01b24"));
  CHECK(has("ui_tab_active_fg_color=" + t.accent_fg));
  CHECK(has("ui_main_bg_color=" + t.window));
  CHECK(has("ui_text_bg_color=" + t.base));
  CHECK(has("ui_fg_color=" + t.text));
  CHECK(has("font_sans_serif=Cantarell"));
  // every setting is one of Dillo's ("name=value" lines after the comment)
  size_t lines = 0;
  for (size_t p = 0; (p = rc.find('\n', p)) != std::string::npos; p++) lines++;
  CHECK(has("bg_color=0xffffff"));
  CHECK_EQ(lines, size_t(13));
  // the toolbar icons: every button the patch themes, each with a name to try
  CHECK_EQ(dillotheme::icon_dir_rc("/run/x"), std::string("ui_icon_dir=/run/x\n"));
  size_t found = 0;
  for (const auto &ic : dillotheme::toolbar_icons()) {
    CHECK(!ic.second.empty());
    for (const char *n : {"back", "forward", "home", "reload", "save", "stop", "bookmarks", "tools", "search",
                          "help", "clear"})
      if (ic.first == n) found++;
  }
  CHECK_EQ(found, size_t(11));
  CHECK_EQ(dillotheme::toolbar_icons().size(), size_t(11));
  return test_result("dillo-theme");
}
