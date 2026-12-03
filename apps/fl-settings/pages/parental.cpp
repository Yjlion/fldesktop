// Parental Controls: what a standard account may run and install, the age
// rating of apps it sees, and when it may log in, kept by malcontent. Like
// Orca on the Accessibility page, malcontent is optional: without it the
// page explains how to get it.
#include "fld/i18n.h"
#include <FL/Fl.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Browser.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Input.H>

#include <algorithm>
#include <functional>
#include <memory>
#include <set>
#include <thread>

#include "fld/desktop_entry.h"
#include "fld/parental.h"
#include "fld/util.h"
#include "fld/widgets.h"
#include "settings_common.h"
#include "settings_page.h"
#include "users_model.h"

namespace fld {
namespace {

namespace pc = parental;

const int kAges[] = {-1, 3, 7, 12, 16, 18};

// a choice item's label: no submenus or shortcuts
std::string menu_label(const std::string &s) {
  std::string e;
  for (char ch : escape_at(s)) {
    if (ch == '/' || ch == '\\' || ch == '&' || ch == '_') e += '\\';
    e += ch;
  }
  return e;
}

// runs work on a thread, then done on the FLTK thread while the page lives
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

class ParentalPage : public Fl_Group {
public:
  std::shared_ptr<bool> alive = std::make_shared<bool>(true);
  std::vector<users::Account> children;
  std::vector<AppRow> rows;
  pc::AppFilter filter;
  pc::SessionLimits limits;
  bool busy = false;
  bool age_changed = false; // the stored rating is kept unless the choice changes

  Fl_Choice *who = nullptr, *age = nullptr;
  Fl_Box *status = nullptr;
  Fl_Check_Browser *apps = nullptr;
  Fl_Check_Button *user_install = nullptr, *system_install = nullptr, *schedule = nullptr;
  Fl_Input *from = nullptr, *to = nullptr;
  Fl_Button *apply = nullptr, *revert = nullptr;
  std::vector<Fl_Widget *> controls;

  ~ParentalPage() override { *alive = false; }

  ParentalPage(int X, int Y, int W, int H) : Fl_Group(X, Y, W, H) {
    int cy;
    Fl_Group *g = page_group(X, Y, W, H, N_("Parental Controls"), cy);
    resizable(g);
    Form f(g, X + 24, cy, std::min(W - 48, 640));
    int wx, wy, ww;
    bool have = pc::installed();
    auto changed = [](Fl_Widget *, void *d) { ((ParentalPage *)d)->update(); };

    {
      std::string pw, gt;
      read_file("/etc/passwd", pw);
      read_file("/etc/group", gt);
      auto gs = users::parse_group(gt);
      auto as = users::parse_passwd(pw);
      users::attach_groups(as, gs, users::admin_group(gs));
      for (auto &a : as)
        if (!a.admin) children.push_back(a);
    }

    f.row(_("Account:"), 28, wx, wy, ww);
    who = new Fl_Choice(wx, wy, std::min(ww, 280), 28);
    for (auto &a : children) {
      std::string l = a.real_name.empty() ? a.name : a.real_name + " (" + a.name + ")";
      who->add(menu_label(l).c_str());
    }
    if (!children.empty()) who->value(0);
    who->callback([](Fl_Widget *, void *d) { ((ParentalPage *)d)->load(); }, this);
    f.row("", 20, wx, wy, ww);
    status = new Fl_Box(wx, wy, ww, 20);
    status->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP);
    status->labelcolor(fl_inactive(FL_FOREGROUND_COLOR));

    f.heading(_("Applications"));
    f.row(_("Allowed apps:"), 240, wx, wy, ww);
    apps = new Fl_Check_Browser(wx, wy, ww, 240);
    apps->when(FL_WHEN_CHANGED);
    apps->callback(changed, this);
    f.note(_("Unticked apps are left out of the menus and the launcher, and unticked Flatpak apps can't be "
             "started at all."), 2);
    for (auto &e : all_applications(true)) {
      if (e.no_display || e.hidden || e.type != "Application") continue;
      AppRow r{e, e.flatpak_id.empty() ? pc::entry_program(e) : pc::flatpak_ref_for(e.flatpak_id)};
      if (r.key.empty()) continue;
      rows.push_back(r);
      apps->add(escape_at(e.name).c_str(), 1);
    }

    f.heading(_("Installing Apps"));
    user_install = check(f, _("Can install Flatpak apps for their own account"));
    system_install = check(f, _("Can install Flatpak apps for everyone"));

    f.heading(_("Age Rating"));
    f.row(_("Apps suitable for:"), 28, wx, wy, ww);
    age = new Fl_Choice(wx, wy, 220, 28);
    age->add(_("Any age (no limit)|Ages 3 and up|Ages 7 and up|Ages 12 and up|Ages 16 and up|Ages 18 and up"));
    age->value(0);
    age->callback([](Fl_Widget *, void *d) {
      ((ParentalPage *)d)->age_changed = true;
    }, this);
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

    f.space(8);
    f.row("", 30, wx, wy, ww);
    apply = new Fl_Button(wx, wy, 120, 30, _("Apply…"));
    apply->tooltip(_("Asks for an administrator's password"));
    apply->callback([](Fl_Widget *, void *d) { ((ParentalPage *)d)->save(); }, this);
    revert = new Fl_Button(wx + 128, wy, 120, 30, _("Revert"));
    revert->callback([](Fl_Widget *, void *d) { ((ParentalPage *)d)->load(); }, this);

    if (!have)
      f.note(_("Install malcontent to set parental controls. Flatpak and the fldesktop menus and launcher "
               "follow them."), 2);
    else if (children.empty())
      f.note(_("Parental controls are for standard accounts. Add one on the Users page."), 2);
    g->end();
    end();

    controls = {who, apps, user_install, system_install, age, schedule, from, to, apply, revert};
    if (!have || children.empty()) {
      for (auto *w : controls) w->deactivate();
      status->copy_label(!have ? _("malcontent is not installed") : _("No standard accounts"));
    } else {
      load();
    }
  }

  Fl_Check_Button *check(Form &f, const char *label) {
    int wx, wy, ww;
    f.row("", 26, wx, wy, ww);
    Fl_Check_Button *b = new fld::CheckButton(wx, wy, ww, 26, label);
    b->callback([](Fl_Widget *, void *d) { ((ParentalPage *)d)->update(); }, this);
    return b;
  }

  unsigned uid() const { return children[std::max(0, who->value())].uid; }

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
    if (children.empty()) return;
    unsigned u = uid();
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
        who->activate();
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
    unsigned u = uid();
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

Fl_Group *create(int x, int y, int w, int h) { return new ParentalPage(x, y, w, h); }
} // namespace

PageInfo page_parental() {
  return {"parental", _("Parental Controls"), "preferences-system-parental-controls", "System",
          _("parental controls child children kids family restrict block apps age rating screen time malcontent"),
          create};
}

} // namespace fld
