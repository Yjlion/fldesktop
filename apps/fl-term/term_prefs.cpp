// fl-term: profiles, settings and the preferences dialog
#include "fld/i18n.h"
#include "term_app.h"


// ---- profiles --------------------------------------------------------------------

static void save_profiles() {
  fld::Ini ini;
  ini.load(term::config_path());
  term::store_profiles(g.profiles, ini);
  term::store(g.set, ini);
  if (!ini.save(term::config_path())) fl_alert(_("Could not save %s"), term::config_path().c_str());
}

namespace {
struct ProfileDlg {
  Fl_Hold_Browser *list;
  Fl_Input *name, *command, *cwd;
  Fl_Choice *scheme;
  Fl_Spinner *font;
  Fl_Check_Button *def;
  std::vector<term::Profile> ps;
  std::string def_name;
  int sel = -1;
};
const char *kProfileSchemes[] = {"", "dark", "light", "red", "green", "blue"};
} // namespace

static void profile_store(ProfileDlg &d) {
  if (d.sel < 0 || d.sel >= (int)d.ps.size()) return;
  term::Profile &p = d.ps[(size_t)d.sel];
  std::string n = fld::trim(d.name->value());
  if (!n.empty() && n.find(']') == std::string::npos) {
    if (d.def_name == p.name) d.def_name = n;
    p.name = n;
  }
  p.command = d.command->value();
  p.cwd = d.cwd->value();
  p.scheme = kProfileSchemes[std::max(0, d.scheme->value())];
  p.font_size = (int)d.font->value();
  if (d.def->value()) d.def_name = p.name;
  else if (d.def_name == p.name) d.def_name.clear();
}

static void profile_show(ProfileDlg &d) {
  d.list->clear();
  for (auto &p : d.ps) d.list->add(fld::escape_at(p.name + (p.name == d.def_name ? "  (default)" : "")).c_str());
  bool have = d.sel >= 0 && d.sel < (int)d.ps.size();
  for (Fl_Widget *w : std::initializer_list<Fl_Widget *>{d.name, d.command, d.cwd, d.scheme, d.font, d.def})
    if (have) w->activate(); else w->deactivate();
  if (!have) return;
  d.list->value(d.sel + 1);
  const term::Profile &p = d.ps[(size_t)d.sel];
  d.name->value(p.name.c_str());
  d.command->value(p.command.c_str());
  d.cwd->value(p.cwd.c_str());
  d.scheme->value(0);
  for (int k = 0; k < 6; k++)
    if (p.scheme == kProfileSchemes[k]) d.scheme->value(k);
  d.font->value(p.font_size);
  d.def->value(p.name == d.def_name);
}

void profiles_dialog() {
  ProfileDlg d;
  load_profiles();
  d.ps = g.profiles;
  d.def_name = g.set.default_profile;
  d.sel = d.ps.empty() ? -1 : 0;
  const int W = 560, H = 330;
  Fl_Double_Window *w = new Fl_Double_Window(W, H, _("Terminal Profiles"));
  d.list = new Fl_Hold_Browser(12, 12, 170, H - 96);
  auto *add = new Fl_Button(12, H - 78, 82, 28, _("Add"));
  auto *del = new Fl_Button(100, H - 78, 82, 28, _("Remove"));
  int lx = 300, fw = W - lx - 12, y = 12;
  d.name = new Fl_Input(lx, y, fw, 28, _("Name:"));
  y += 36;
  d.command = new Fl_Input(lx, y, fw, 28, _("Command:"));
  d.command->tooltip(_("Empty: your shell. A command line, e.g. tmux new -A -s main"));
  y += 36;
  d.cwd = new Fl_Input(lx, y, fw, 28, _("Start in:"));
  d.cwd->tooltip(_("Empty: the current tab's folder"));
  y += 36;
  d.scheme = new Fl_Choice(lx, y, fw, 28, _("Color scheme:"));
  d.scheme->add(_("The general one|Dark|Light|Dark red|Dark green|Dark blue"));
  y += 36;
  d.font = new Fl_Spinner(lx, y, 80, 28, _("Font size:"));
  d.font->range(0, 48);
  d.font->tooltip(_("0: the general size"));
  y += 36;
  d.def = new fld::CheckButton(lx, y, fw, 28, _("Use for new tabs and windows"));
  auto *ok = new fld::ReturnButton(W - 112, H - 42, 100, 30, _("Close"));
  ok->callback([](Fl_Widget *b, void *) { b->window()->hide(); });
  d.list->callback([](Fl_Widget *, void *v) {
    ProfileDlg &d = *(ProfileDlg *)v;
    profile_store(d);
    d.sel = d.list->value() - 1;
    profile_show(d);
  }, &d);
  add->callback([](Fl_Widget *, void *v) {
    ProfileDlg &d = *(ProfileDlg *)v;
    profile_store(d);
    term::Profile p;
    for (int n = 1;; n++) {
      p.name = n == 1 ? std::string(_("New Profile")) : fld::format(_("New Profile %s"), {std::to_string(n)});
      if (!term::find_profile(d.ps, p.name)) break;
    }
    d.ps.push_back(p);
    d.sel = (int)d.ps.size() - 1;
    profile_show(d);
    d.name->take_focus();
  }, &d);
  del->callback([](Fl_Widget *, void *v) {
    ProfileDlg &d = *(ProfileDlg *)v;
    if (d.sel < 0) return;
    if (d.ps[(size_t)d.sel].name == d.def_name) d.def_name.clear();
    d.ps.erase(d.ps.begin() + d.sel);
    d.sel = std::min(d.sel, (int)d.ps.size() - 1);
    profile_show(d);
  }, &d);
  w->end();
  w->set_modal();
  profile_show(d);
  w->show();
  while (w->shown()) Fl::wait();
  profile_store(d);
  // names must be unique: later duplicates get a number
  for (size_t i = 0; i < d.ps.size(); i++)
    for (size_t k = 0; k < i; k++)
      if (d.ps[k].name == d.ps[i].name) d.ps[i].name += " " + std::to_string(i + 1);
  g.profiles = d.ps;
  g.set.default_profile = term::find_profile(g.profiles, d.def_name) ? d.def_name : "";
  save_profiles();
  Fl::delete_widget(w);
}

void new_window() {
  TermWidget *t = cur();
  std::string dir = t ? t->current_dir() : "";
  std::vector<std::string> argv{"fl-term"};
  if (!dir.empty()) { argv.push_back("--workdir"); argv.push_back(dir); }
  fld::spawn(argv);
}

// SSH connections and helper commands open in a new tab of this window
void open_ssh_tab(const std::vector<std::string> &cmd, const std::string &title,
                         const std::string &scheme, bool hold, bool hold_on_error) {
  TabSpec s;
  s.cmd = cmd;
  s.title = title;
  s.scheme = scheme;
  s.hold = hold;
  s.hold_on_error = hold_on_error;
  add_tab(s);
}

static void apply_settings() {
  for (auto &tb : g.tabs)
    for (TermWidget *t : tb.panes) {
      if (!tb.own_scheme) t->set_colors(*scheme_colors(g.set.scheme));
      t->set_font_size(g.set.font_size > 0 ? g.set.font_size : fld::mono_size());
      t->set_scrollback_limit((size_t)g.set.scrollback);
      t->set_opacity(g.set.opacity);
    }
  update_opaque_region();
  relayout();
}

static void save_settings() {
  if (!term::save_file(g.set)) fl_alert(_("Could not save %s"), term::config_path().c_str());
}

void toggle_menubar() {
  g.set.show_menubar = !g.set.show_menubar;
  relayout();
  save_settings();
}

void set_tabs_mode(term::TabsMode m) {
  g.set.tabs = m;
  relayout();
  save_settings();
}

// ---- preferences ----------------------------------------------------------------

void preferences_dialog() {
  static const char *schemes[] = {"dark", "light", "red", "green", "blue"};
  static const char *scheme_labels[] = {N_("Dark"), N_("Light"), N_("Dark red"), N_("Dark green"), N_("Dark blue")};
  Fl_Double_Window *d = new Fl_Double_Window(420, 300, _("Terminal Preferences"));
  int lx = 160, y = 16;
  Fl_Choice *sch = new Fl_Choice(lx, y, 240, 28, _("Color scheme:"));
  for (int i = 0; i < 5; i++) {
    sch->add(_(scheme_labels[i]));
    if (g.set.scheme == schemes[i]) sch->value(i);
  }
  if (sch->value() < 0) sch->value(0);
  y += 38;
  Fl_Spinner *font = new Fl_Spinner(lx, y, 80, 28, _("Font size:"));
  font->range(6, 48);
  font->value(g.set.font_size > 0 ? g.set.font_size : (cur() ? cur()->font_size() : fld::mono_size()));
  y += 38;
  Fl_Spinner *sb = new Fl_Spinner(lx, y, 110, 28, _("Scrollback lines:"));
  sb->range(0, 1000000);
  sb->step(1000);
  sb->value(g.set.scrollback);
  y += 38;
  Fl_Hor_Value_Slider *op = new Fl_Hor_Value_Slider(lx, y, 240, 28, _("Background opacity:"));
  op->align(FL_ALIGN_LEFT);
  op->range(20, 100);
  op->step(5);
  op->value((int)lround(g.set.opacity * 100));
  op->tooltip(_("Below 100% the desktop shows through the terminal background (in percent)"));
  y += 38;
  Fl_Check_Button *mb = new fld::CheckButton(lx, y, 240, 28, _("Show the menu bar"));
  mb->value(g.set.show_menubar);
  y += 34;
  Fl_Choice *tabs = new Fl_Choice(lx, y, 240, 28, _("Tab bar:"));
  tabs->add(_("Show with two or more tabs"));
  tabs->add(_("Always show"));
  tabs->add(_("Never show"));
  tabs->value((int)g.set.tabs);
  y += 52;
  Fl_Button *cancel = new Fl_Button(420 - 220, y, 100, 30, _("Cancel"));
  Fl_Return_Button *ok = new fld::ReturnButton(420 - 112, y, 100, 30, _("OK"));
  d->end();
  d->set_modal();
  fld::set_window_icon(d, "utilities-terminal");
  // live preview of the opacity
  op->callback([](Fl_Widget *w, void *) {
    double o = ((Fl_Valuator *)w)->value() / 100.0;
    for (auto &tb : g.tabs)
      for (TermWidget *t : tb.panes) t->set_opacity(o);
    double saved = g.set.opacity;
    g.set.opacity = o;
    update_opaque_region();
    g.set.opacity = saved;
  });
  int result = 0;
  cancel->callback([](Fl_Widget *w, void *r) { *(int *)r = 1; w->window()->hide(); }, &result);
  ok->callback([](Fl_Widget *w, void *r) { *(int *)r = 2; w->window()->hide(); }, &result);
  d->callback([](Fl_Widget *w, void *r) { *(int *)r = 1; w->hide(); }, &result);
  d->show();
  while (d->shown()) Fl::wait();
  if (result == 2) {
    g.set.scheme = schemes[std::max(0, sch->value())];
    g.set.font_size = (int)font->value();
    g.set.scrollback = (int)sb->value();
    g.set.opacity = term::clamp_opacity(op->value() / 100.0);
    g.set.show_menubar = mb->value();
    g.set.tabs = (term::TabsMode)std::max(0, tabs->value());
    save_settings();
  }
  apply_settings(); // also undoes the opacity preview on cancel
  Fl::delete_widget(d);
}
