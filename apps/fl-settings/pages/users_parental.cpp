// Users > Parental Controls…: what a standard account may run and install,
// the age rating of apps it sees, and when it may log in, kept by malcontent
// (optional: the button is greyed out without it).
#include "fld/i18n.h"
#include <FL/Fl.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Browser.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Input.H>

#include <algorithm>
#include <functional>
#include <memory>
#include <set>
#include <thread>

#include "fld/desktop_entry.h"
#include "fld/parental.h"
#include "fld/theme.h"
#include "fld/util.h"
#include "fld/widgets.h"
#include "settings_common.h"
#include "users_dialogs.h"

namespace fld {
namespace users_ui {
namespace {

namespace pc = parental;

const int kAges[] = {-1, 3, 7, 12, 16, 18};

// runs work on a thread, then done on the FLTK thread while the dialog lives
void in_background(std::shared_ptr<bool> alive, std::function<void()> work, std::function<void()> done) {
  std::thread([alive, work, done] {
    work();
    auto *d = new std::function<void()>([alive, done] {
      if (*alive) done();
    });
    Fl::awake([](void *p) {
      auto *f = (std::function<void()> *)p;
      (*f)();
      delete f;
    }, d);
  }).detach();
}

struct AppRow {
  DesktopEntry entry;
  std::string key; // what the filter lists: the Flatpak ref or the program's path
};

class ParentalDialog : public Fl_Double_Window {
public:
  std::shared_ptr<bool> alive = std::make_shared<bool>(true);
  unsigned uid;
  std::string title;
  std::vector<AppRow> rows;
  pc::AppFilter filter;
  pc::SessionLimits limits;
  bool busy = false;
  bool age_changed = false; // the stored rating is kept unless the choice changes

  Fl_Choice *age = nullptr;
  Fl_Box *status = nullptr;
  Fl_Check_Browser *apps = nullptr;
  Fl_Check_Button *user_install = nullptr, *system_install = nullptr, *schedule = nullptr;
  Fl_Input *from = nullptr, *to = nullptr;
  Fl_Button *apply = nullptr, *revert = nullptr, *close_b = nullptr;
  std::vector<Fl_Widget *> controls;

  ~ParentalDialog() override { *alive = false; }

  // two columns: the apps on the left, the rest on the right
  ParentalDialog(const users::Account &a) : Fl_Double_Window(800, 480), uid(a.uid) {
    std::string who = a.real_name.empty() ? a.name : a.real_name;
    title = std::string(_("Parental Controls")) + " – " + who;
    label(title.c_str());
    set_modal();
    // Form measures from its group's top: a group at 0,0 (a window's y() is
    // where it is on the screen)
    Fl_Group *g = new Fl_Group(0, 0, 800, 480);
    g->box(FL_FLAT_BOX);
    g->color(palette().bg2);
    auto changed = [](Fl_Widget *, void *d) { ((ParentalDialog *)d)->update(); };
    int wx, wy, ww;

    Form left(g, 20, 14, 360, 0);
    left.heading(_("Allowed Apps"));
    left.row("", 300, wx, wy, ww);
    apps = new Fl_Check_Browser(wx, wy, ww, 300);
    apps->when(FL_WHEN_CHANGED);
    apps->callback(changed, this);
    left.note(_("Unticked apps are left out of the menus and the launcher, and unticked Flatpak apps can't be "
                "started at all."), 3);
    for (auto &e : all_applications(true)) {
      if (e.no_display || e.hidden || e.type != "Application") continue;
      AppRow r{e, e.flatpak_id.empty() ? pc::entry_program(e) : pc::flatpak_ref_for(e.flatpak_id)};
      if (r.key.empty()) continue;
      rows.push_back(r);
      apps->add(escape_at(e.name).c_str(), 1);
    }

    Form f(g, 404, 14, 376, 0);
    f.heading(_("Installing Apps"));
    user_install = check(f, _("Can install Flatpak apps for their own account"));
    system_install = check(f, _("Can install Flatpak apps for everyone"));

    f.heading(_("Age Rating"));
    f.row("", 28, wx, wy, ww);
    age = new Fl_Choice(wx, wy, 220, 28);
    age->add(_("Any age (no limit)|Ages 3 and up|Ages 7 and up|Ages 12 and up|Ages 16 and up|Ages 18 and up"));
    age->value(0);
    age->callback([](Fl_Widget *, void *d) { ((ParentalDialog *)d)->age_changed = true; }, this);
    f.note(_("App stores hide apps rated for older people."));

    f.heading(_("Screen Time"));
    schedule = check(f, _("Only allow logging in between"));
    f.row("", 28, wx, wy, ww);
    from = new Fl_Input(wx + 24, wy, 70, 28);
    Fl_Box *and_ = new Fl_Box(wx + 98, wy, 40, 28, _("and"));
    and_->align(FL_ALIGN_CENTER | FL_ALIGN_INSIDE);
    to = new Fl_Input(wx + 142, wy, 70, 28);
    for (Fl_Input *in : {from, to}) {
      in->when(FL_WHEN_CHANGED);
      in->callback(changed, this);
    }
    from->value("08:00");
    to->value("20:00");

    int by = std::max(left.y(), f.y()) + 10;
    status = new Fl_Box(20, by, 760, 20);
    status->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP);
    status->labelcolor(palette().fg_dim);
    by += 26;
    apply = new Fl_Button(20, by, 120, 30, _("Apply…"));
    apply->tooltip(_("Asks for an administrator's password"));
    apply->callback([](Fl_Widget *, void *d) { ((ParentalDialog *)d)->save(); }, this);
    revert = new Fl_Button(148, by, 120, 30, _("Revert"));
    revert->callback([](Fl_Widget *, void *d) { ((ParentalDialog *)d)->load(); }, this);
    close_b = new Fl_Button(680, by, 100, 30, _("Close"));
    close_b->callback([](Fl_Widget *, void *d) { ((ParentalDialog *)d)->hide(); }, this);
    int h = by + 30 + 16;
    g->size(800, h);
    g->end();
    size(800, h);
    end();

    controls = {apps, user_install, system_install, age, schedule, from, to, apply, revert};
    load();
  }

  Fl_Check_Button *check(Form &f, const char *label) {
    int wx, wy, ww;
    f.row("", 26, wx, wy, ww);
    Fl_Check_Button *b = new fld::CheckButton(wx, wy, ww, 26, label);
    b->callback([](Fl_Widget *, void *d) { ((ParentalDialog *)d)->update(); }, this);
    return b;
  }

  void set_busy(bool b, const std::string &msg) {
    busy = b;
    status->copy_label(msg.c_str());
    for (auto *w : controls) b ? w->deactivate() : w->activate();
    if (!b) update();
    redraw();
  }

  // the controls that depend on others
  void update() {
    if (busy) return;
    unsigned s;
    bool times_ok = pc::parse_time_of_day(from->value(), s) && pc::parse_time_of_day(to->value(), s);
    if (schedule->value()) {
      from->activate();
      to->activate();
    } else {
      from->deactivate();
      to->deactivate();
    }
    if (schedule->value() && !times_ok) apply->deactivate();
    else apply->activate();
  }

  void load() {
    unsigned u = uid;
    auto res = std::make_shared<std::tuple<pc::Status, pc::AppFilter, pc::SessionLimits, std::string>>();
    set_busy(true, _("Reading…"));
    in_background(alive, [u, res] {
      std::get<0>(*res) = pc::load(u, std::get<1>(*res), std::get<2>(*res), std::get<3>(*res));
    }, [this, res] {
      pc::Status s = std::get<0>(*res);
      set_busy(false, "");
      if (s != pc::Status::Ok) {
        filter = pc::AppFilter();
        limits = pc::SessionLimits();
        status->copy_label(s == pc::Status::NotAuthorized ? _("Not allowed to read this account's controls")
                           : s == pc::Status::NotInstalled ? _("malcontent is not running (AccountsService?)")
                                                           : std::get<3>(*res).c_str());
        // what is shown isn't the account's: nothing to change until it is read
        fill();
        for (auto *w : controls) w->deactivate();
        revert->activate();
        return;
      }
      filter = std::get<1>(*res);
      limits = std::get<2>(*res);
      fill();
    });
  }

  // the filter on the widgets
  void fill() {
    for (size_t i = 0; i < rows.size(); i++) apps->checked((int)i + 1, pc::entry_allowed(filter, rows[i].entry));
    user_install->value(filter.user_install);
    system_install->value(filter.system_install);
    int a = pc::age_for_oars(filter.oars), idx = 0;
    // the highest choice the filter allows
    for (int i = 1; i < 6; i++)
      if (a >= 0 && kAges[i] <= a) idx = i;
    if (a >= 0 && idx == 0) idx = 1;
    age->value(idx);
    age_changed = false;
    schedule->value(limits.daily);
    if (limits.daily) {
      from->value(pc::format_time_of_day(limits.start).c_str());
      to->value(pc::format_time_of_day(limits.end).c_str());
    }
    if (filter.allowlist) status->copy_label(_("Only the ticked apps are allowed (set by another program)"));
    update();
    redraw();
  }

  // the widgets on the filter
  void collect() {
    std::set<std::string> managed;
    for (auto &r : rows) managed.insert(r.key);
    std::vector<std::string> list;
    // entries the list doesn't show (content types, apps not installed) stay
    for (auto &a : filter.apps)
      if (!managed.count(a)) list.push_back(a);
    std::set<std::string> added;
    for (size_t i = 0; i < rows.size(); i++) {
      bool on = apps->checked((int)i + 1);
      if (on == filter.allowlist && added.insert(rows[i].key).second) list.push_back(rows[i].key);
    }
    filter.apps = list;
    filter.user_install = user_install->value();
    filter.system_install = system_install->value();
    if (age_changed) filter.oars = pc::oars_for_age(kAges[std::max(0, age->value())]);
    limits.daily = schedule->value();
    if (limits.daily) {
      pc::parse_time_of_day(from->value(), limits.start);
      pc::parse_time_of_day(to->value(), limits.end);
    }
  }

  void save() {
    collect();
    unsigned u = uid;
    auto f = filter;
    auto l = limits;
    auto res = std::make_shared<std::pair<pc::Status, std::string>>();
    set_busy(true, _("Saving…"));
    in_background(alive, [u, f, l, res] { res->first = pc::save(u, f, l, res->second); }, [this, res] {
      set_busy(false, res->first == pc::Status::Ok              ? _("Saved")
                      : res->first == pc::Status::NotAuthorized ? _("Not saved: an administrator has to allow it")
                                                                : res->second);
    });
  }
};

} // namespace

void parental_dialog(const users::Account &a) {
  auto *d = new ParentalDialog(a);
  d->show();
  while (d->shown()) Fl::wait();
  delete d; // a load or save still running finds it gone (alive)
}

} // namespace users_ui
} // namespace fld
