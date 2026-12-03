// Parental controls through malcontent (optional: everything here works, and
// allows everything, when malcontent is not installed).
//
// malcontent keeps a user's controls as AccountsService properties on the
// user's object (org.freedesktop.Accounts.FindUserById):
//
//  com.endlessm.ParentalControls.AppFilter
//    AppFilter (bas)               allow-list?, flatpak refs and program paths
//    OarsFilter (sa{ss})           "oars-1.1", attribute -> none/mild/moderate/intense
//    AllowUserInstallation (b), AllowSystemInstallation (b)
//  com.endlessm.ParentalControls.SessionLimits
//    LimitType (u)                 0 none, 1 daily schedule (pam_malcontent)
//    DailySchedule (uu)            seconds after midnight: start, end
//
// Flatpak checks the app filter itself; fldesktop's menus, launcher and
// openers check it through all_applications() and DesktopEntry::launch().
#pragma once
#include <map>
#include <string>
#include <vector>

namespace fld {
struct DesktopEntry;

namespace parental {

struct AppFilter {
  bool allowlist = false;                  // false: `apps` are blocked; true: only they are allowed
  std::vector<std::string> apps;           // "app/<id>/<arch>/<branch>" refs and absolute program paths
  std::map<std::string, std::string> oars; // oars-1.1 attribute -> highest allowed value
  bool user_install = true, system_install = false;
  bool empty() const { return !allowlist && apps.empty() && oars.empty(); }
};

struct SessionLimits {
  bool daily = false;       // LimitType 1
  unsigned start = 0;       // seconds after midnight
  unsigned end = 86400;
};

// --- rules (no D-Bus; unit tested) ----------------------------------------------

bool path_allowed(const AppFilter &f, const std::string &abs_path);
bool flatpak_ref_allowed(const AppFilter &f, const std::string &ref);
bool flatpak_app_allowed(const AppFilter &f, const std::string &app_id);
// as mct_app_filter_is_appinfo_allowed: the program (Exec's first word found
// on PATH) and, for Flatpak apps (X-Flatpak), the app id
bool entry_allowed(const AppFilter &f, const DesktopEntry &e);
// the entry's program as an absolute path ("" when not found)
std::string entry_program(const DesktopEntry &e);

// "app/org.example.App/x86_64/stable" -> "org.example.App" ("" if not a ref)
std::string ref_app_id(const std::string &ref);
// the installed ref of a Flatpak app id (from <installation>/app/<id>/current),
// else "app/<id>/<this arch>/stable"
std::string flatpak_ref_for(const std::string &app_id,
                            const std::vector<std::string> &installations = {});

// OARS 1.1 ratings: "none" < "mild" < "moderate" < "intense"
int oars_level(const std::string &value); // 0..3, -1 unknown
const std::vector<std::string> &oars_attributes();
// The filter values for "suitable for age" (AppStream's Common Sense Media
// mapping); age < 0 (no limit) gives an empty map
std::map<std::string, std::string> oars_for_age(int age);
// The age a filter stands for (the reverse); -1 when it is empty
int age_for_oars(const std::map<std::string, std::string> &filter);
// An app's rating against the filter: every attribute at most the filter's
bool oars_allowed(const AppFilter &f, const std::map<std::string, std::string> &rating);

// "08:30" <-> seconds after midnight
std::string format_time_of_day(unsigned seconds);
bool parse_time_of_day(const std::string &s, unsigned &seconds);

// --- malcontent over D-Bus (system bus; FLD_MCT_BUS=session for tests) --------

// Is malcontent installed (its AccountsService interface files)?
bool installed();

enum class Status { Ok, NotInstalled, NotAuthorized, Failed };

// Blocking calls; run them off the UI thread. err gets the reason.
Status load(unsigned uid, AppFilter &filter, SessionLimits &limits, std::string &err);
// Sets the properties; asks for an administrator through polkit
Status save(unsigned uid, const AppFilter &filter, const SessionLimits &limits, std::string &err);

// The current user's app filter, read once per process (false and an empty
// filter when malcontent or the bus is not there).
const AppFilter &current_user_filter();
// for tests
void set_current_user_filter(const AppFilter &f);

} // namespace parental
} // namespace fld
