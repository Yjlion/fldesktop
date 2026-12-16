#include "fld/i18n.h"
#include "fld/parental.h"

#include <sys/utsname.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>

#include "fld/desktop_entry.h"
#include "fld/util.h"

#ifdef FLD_HAVE_GIO
#include <gio/gio.h>
#endif

namespace fld {
namespace parental {

// --- rules ---------------------------------------------------------------------

namespace {
bool listed(const AppFilter &f, const std::string &s) {
  return std::find(f.apps.begin(), f.apps.end(), s) != f.apps.end();
}
// the list says yes: on an allow-list when listed, on a block-list when not
bool verdict(const AppFilter &f, bool in_list) { return f.allowlist ? in_list : !in_list; }
} // namespace

std::string ref_app_id(const std::string &ref) {
  auto parts = split(ref, '/', true);
  if (parts.size() != 4 || (parts[0] != "app" && parts[0] != "runtime") || parts[1].empty() || parts[2].empty() ||
      parts[3].empty())
    return "";
  return parts[1];
}

bool path_allowed(const AppFilter &f, const std::string &abs_path) {
  return verdict(f, listed(f, abs_path));
}

bool flatpak_ref_allowed(const AppFilter &f, const std::string &ref) {
  return verdict(f, listed(f, ref));
}

bool flatpak_app_allowed(const AppFilter &f, const std::string &app_id) {
  bool in_list = false;
  for (auto &a : f.apps)
    if (a.compare(0, 4, "app/") == 0 && ref_app_id(a) == app_id) in_list = true;
  return verdict(f, in_list);
}

std::string entry_program(const DesktopEntry &e) {
  auto argv = shell_split(desktop_unescape(e.exec));
  if (argv.empty()) return "";
  return argv[0][0] == '/' ? argv[0] : which(argv[0]);
}

// as malcontent: each rule that decides (blocked on a block-list, allowed on
// an allow-list) settles it; when none does, a block-list allows and an
// allow-list doesn't
bool entry_allowed(const AppFilter &f, const DesktopEntry &e) {
  if (f.empty()) return true;
  auto decides = [&](bool allowed) { return f.allowlist ? allowed : !allowed; };
  std::string prog = entry_program(e);
  if (!prog.empty() && decides(path_allowed(f, prog))) return f.allowlist;
  for (auto &t : e.mime_types)
    if (decides(verdict(f, listed(f, t)))) return f.allowlist;
  if (!e.flatpak_id.empty() && decides(flatpak_app_allowed(f, e.flatpak_id))) return f.allowlist;
  return !f.allowlist;
}

std::string flatpak_ref_for(const std::string &app_id, const std::vector<std::string> &installations) {
  std::vector<std::string> dirs = installations;
  if (dirs.empty()) dirs = {data_home() + "/flatpak", "/var/lib/flatpak"};
  for (auto &d : dirs) {
    char buf[256];
    std::string link = d + "/app/" + app_id + "/current";
    ssize_t n = readlink(link.c_str(), buf, sizeof buf - 1);
    if (n <= 0) continue;
    buf[n] = 0;
    std::string t = buf; // "x86_64/stable"
    if (std::count(t.begin(), t.end(), '/') == 1) return "app/" + app_id + "/" + t;
  }
  std::string arch = "x86_64";
  struct utsname u;
  if (uname(&u) == 0) {
    arch = u.machine;
    if (arch == "armv7l" || arch == "armv8l") arch = "arm";
    else if (arch == "i686" || arch == "i586") arch = "i386";
  }
  return "app/" + app_id + "/" + arch + "/stable";
}

int oars_level(const std::string &v) {
  if (v == "none") return 0;
  if (v == "mild") return 1;
  if (v == "moderate") return 2;
  if (v == "intense") return 3;
  return -1;
}

namespace {
const char *kLevels[] = {"none", "mild", "moderate", "intense"};
// AppStream's OARS to Common Sense Media age mapping (as-content-rating.c):
// the age from which each value (none, mild, moderate, intense) is suitable
struct Csm {
  const char *id;
  int age[4];
};
const Csm kCsm[] = {
    {"violence-cartoon", {0, 3, 4, 6}},        {"violence-fantasy", {0, 3, 7, 8}},
    {"violence-realistic", {0, 4, 9, 14}},     {"violence-bloodshed", {0, 9, 11, 18}},
    {"violence-sexual", {0, 18, 18, 18}},      {"drugs-alcohol", {0, 11, 13, 16}},
    {"drugs-narcotics", {0, 12, 14, 17}},      {"drugs-tobacco", {0, 10, 13, 13}},
    {"sex-nudity", {0, 12, 14, 14}},           {"sex-themes", {0, 13, 14, 15}},
    {"language-profanity", {0, 8, 11, 14}},    {"language-humor", {0, 3, 8, 14}},
    {"language-discrimination", {0, 9, 10, 11}}, {"money-advertising", {0, 7, 8, 10}},
    {"money-gambling", {0, 7, 10, 18}},        {"money-purchasing", {0, 12, 14, 15}},
    {"social-chat", {0, 4, 10, 13}},           {"social-audio", {0, 15, 15, 15}},
    {"social-contacts", {0, 12, 12, 12}},      {"social-info", {0, 0, 13, 13}},
    {"social-location", {0, 13, 13, 13}},
    // OARS 1.1
    {"sex-homosexuality", {0, 13, 14, 15}},    {"sex-prostitution", {0, 12, 14, 18}},
    {"sex-adultery", {0, 8, 10, 18}},          {"sex-appearance", {0, 10, 10, 15}},
    {"violence-worship", {0, 13, 15, 18}},     {"violence-desecration", {0, 13, 15, 18}},
    {"violence-slavery", {0, 13, 15, 18}},
};
} // namespace

const std::vector<std::string> &oars_attributes() {
  static std::vector<std::string> v = [] {
    std::vector<std::string> r;
    for (auto &m : kCsm) r.push_back(m.id);
    return r;
  }();
  return v;
}

std::map<std::string, std::string> oars_for_age(int age) {
  std::map<std::string, std::string> r;
  if (age < 0) return r;
  for (auto &m : kCsm) {
    // the highest value whose age is not above the limit
    int lv = 0;
    for (int i = 3; i >= 1; i--)
      if (m.age[i] <= age) {
        lv = i;
        break;
      }
    r[m.id] = kLevels[lv];
  }
  return r;
}

int age_for_oars(const std::map<std::string, std::string> &filter) {
  if (filter.empty()) return -1;
  int age = 0;
  for (auto &m : kCsm) {
    // as malcontent's own page: an attribute the filter doesn't name counts as 0
    auto it = filter.find(m.id);
    int lv = it == filter.end() ? -1 : oars_level(it->second);
    if (lv >= 0) age = std::max(age, m.age[lv]);
  }
  return age;
}

bool oars_allowed(const AppFilter &f, const std::map<std::string, std::string> &rating) {
  for (auto &kv : rating) {
    auto it = f.oars.find(kv.first);
    if (it == f.oars.end()) continue; // not filtered
    int have = oars_level(kv.second), max = oars_level(it->second);
    if (have > 0 && max >= 0 && have > max) return false;
  }
  return true;
}

std::string format_time_of_day(unsigned s) {
  if (s >= 86400) s = 86400 - 60;
  char b[8];
  snprintf(b, sizeof b, "%02u:%02u", s / 3600, s / 60 % 60);
  return b;
}

bool parse_time_of_day(const std::string &in, unsigned &seconds) {
  unsigned h, m;
  char extra;
  if (sscanf(in.c_str(), "%u:%u%c", &h, &m, &extra) != 2 || h > 24 || m > 59 || (h == 24 && m)) return false;
  seconds = h * 3600 + m * 60;
  return true;
}

// --- D-Bus ---------------------------------------------------------------------

namespace {
const char *kAppIface = "com.endlessm.ParentalControls.AppFilter";
const char *kLimitsIface = "com.endlessm.ParentalControls.SessionLimits";

std::mutex g_mutex;
bool g_have_current = false, g_fixed = false;
AppFilter g_current;
time_t g_read_at = 0;
} // namespace

bool installed() {
  if (getenv("FLD_MCT_BUS")) return true; // tests run against a mock
  for (auto &d : data_dirs())
    if (file_exists(d + "/accountsservice/interfaces/" + kAppIface + ".xml")) return true;
  return false;
}

#ifdef FLD_HAVE_GIO
namespace {
GDBusConnection *bus(std::string &err) {
  const char *b = getenv("FLD_MCT_BUS");
  GError *e = nullptr;
  GDBusConnection *c = g_bus_get_sync(b && !strcmp(b, "session") ? G_BUS_TYPE_SESSION : G_BUS_TYPE_SYSTEM, nullptr, &e);
  if (!c) {
    err = e ? e->message : _("no D-Bus");
    g_clear_error(&e);
  }
  return c;
}

Status status_of(GError *e, std::string &err) {
  gchar *remote = g_dbus_error_get_remote_error(e);
  Status s = Status::Failed;
  if (remote) {
    std::string r = remote;
    if (r == "org.freedesktop.Accounts.Error.PermissionDenied" || r == "org.freedesktop.DBus.Error.AccessDenied" ||
        r == "org.freedesktop.DBus.Error.AuthFailed" || r.find("PermissionDenied") != std::string::npos)
      s = Status::NotAuthorized;
    else if (r == "org.freedesktop.DBus.Error.UnknownInterface" || r == "org.freedesktop.DBus.Error.UnknownProperty" ||
             r == "org.freedesktop.DBus.Error.InvalidArgs")
      s = Status::NotInstalled;
  }
  g_free(remote);
  g_dbus_error_strip_remote_error(e);
  err = e->message;
  return s;
}

Status user_path(GDBusConnection *c, unsigned uid, std::string &path, std::string &err) {
  GError *e = nullptr;
  GVariant *r = g_dbus_connection_call_sync(c, "org.freedesktop.Accounts", "/org/freedesktop/Accounts",
                                            "org.freedesktop.Accounts", "FindUserById",
                                            g_variant_new("(x)", (gint64)uid), G_VARIANT_TYPE("(o)"),
                                            G_DBUS_CALL_FLAGS_NONE, 5000, nullptr, &e);
  if (!r) {
    Status s = status_of(e, err);
    g_clear_error(&e);
    return s == Status::NotAuthorized ? s : Status::Failed;
  }
  const char *p;
  g_variant_get(r, "(&o)", &p);
  path = p;
  g_variant_unref(r);
  return Status::Ok;
}

// Properties.GetAll (new ref, a{sv}) or null
GVariant *get_all(GDBusConnection *c, const std::string &path, const char *iface, Status &s, std::string &err) {
  GError *e = nullptr;
  GVariant *r = g_dbus_connection_call_sync(c, "org.freedesktop.Accounts", path.c_str(),
                                            "org.freedesktop.DBus.Properties", "GetAll", g_variant_new("(s)", iface),
                                            G_VARIANT_TYPE("(a{sv})"), G_DBUS_CALL_FLAGS_ALLOW_INTERACTIVE_AUTHORIZATION,
                                            10000, nullptr, &e);
  if (!r) {
    s = status_of(e, err);
    g_clear_error(&e);
    return nullptr;
  }
  GVariant *d = g_variant_get_child_value(r, 0);
  g_variant_unref(r);
  // AccountsService answers an unknown interface with an empty dictionary
  if (g_variant_n_children(d) == 0) {
    g_variant_unref(d);
    s = Status::NotInstalled;
    err = _("malcontent is not installed");
    return nullptr;
  }
  s = Status::Ok;
  return d;
}

bool set_prop(GDBusConnection *c, const std::string &path, const char *iface, const char *name, GVariant *v,
              Status &s, std::string &err) {
  GError *e = nullptr;
  GVariant *r = g_dbus_connection_call_sync(c, "org.freedesktop.Accounts", path.c_str(),
                                            "org.freedesktop.DBus.Properties", "Set",
                                            g_variant_new("(ssv)", iface, name, v), nullptr,
                                            G_DBUS_CALL_FLAGS_ALLOW_INTERACTIVE_AUTHORIZATION, 120000, nullptr, &e);
  if (!r) {
    s = status_of(e, err);
    g_clear_error(&e);
    return false;
  }
  g_variant_unref(r);
  return true;
}

void read_app_filter(GVariant *d, AppFilter &f) {
  f = AppFilter();
  GVariant *v = g_variant_lookup_value(d, "AppFilter", G_VARIANT_TYPE("(bas)"));
  if (v) {
    gboolean allow;
    GVariantIter *it;
    g_variant_get(v, "(bas)", &allow, &it);
    f.allowlist = allow;
    const char *s;
    while (g_variant_iter_next(it, "&s", &s)) f.apps.push_back(s);
    g_variant_iter_free(it);
    g_variant_unref(v);
  }
  v = g_variant_lookup_value(d, "OarsFilter", G_VARIANT_TYPE("(sa{ss})"));
  if (v) {
    const char *kind;
    GVariantIter *it;
    g_variant_get(v, "(&sa{ss})", &kind, &it);
    const char *k, *val;
    if (!strcmp(kind, "oars-1.0") || !strcmp(kind, "oars-1.1"))
      while (g_variant_iter_next(it, "{&s&s}", &k, &val)) f.oars[k] = val;
    g_variant_iter_free(it);
    g_variant_unref(v);
  }
  gboolean b;
  if (g_variant_lookup(d, "AllowUserInstallation", "b", &b)) f.user_install = b;
  if (g_variant_lookup(d, "AllowSystemInstallation", "b", &b)) f.system_install = b;
}
} // namespace

Status load(unsigned uid, AppFilter &filter, SessionLimits &limits, std::string &err) {
  if (!installed()) {
    err = _("malcontent is not installed");
    return Status::NotInstalled;
  }
  GDBusConnection *c = bus(err);
  if (!c) return Status::Failed;
  std::string path;
  Status s = user_path(c, uid, path, err);
  if (s != Status::Ok) {
    g_object_unref(c);
    return s;
  }
  GVariant *d = get_all(c, path, kAppIface, s, err);
  if (d) {
    read_app_filter(d, filter);
    g_variant_unref(d);
    limits = SessionLimits();
    Status ls;
    std::string lerr;
    GVariant *l = get_all(c, path, kLimitsIface, ls, lerr);
    if (l) {
      guint32 type = 0, start = 0, end = 86400;
      g_variant_lookup(l, "LimitType", "u", &type);
      g_variant_lookup(l, "DailySchedule", "(uu)", &start, &end);
      limits.daily = type == 1;
      limits.start = start;
      limits.end = end;
      g_variant_unref(l);
    }
  }
  g_object_unref(c);
  return s;
}

Status save(unsigned uid, const AppFilter &f, const SessionLimits &limits, std::string &err) {
  if (!installed()) {
    err = _("malcontent is not installed");
    return Status::NotInstalled;
  }
  GDBusConnection *c = bus(err);
  if (!c) return Status::Failed;
  std::string path;
  Status s = user_path(c, uid, path, err);
  if (s == Status::Ok) {
    GVariantBuilder apps;
    g_variant_builder_init(&apps, G_VARIANT_TYPE("as"));
    for (auto &a : f.apps) g_variant_builder_add(&apps, "s", a.c_str());
    GVariantBuilder oars;
    g_variant_builder_init(&oars, G_VARIANT_TYPE("a{ss}"));
    for (auto &kv : f.oars) g_variant_builder_add(&oars, "{ss}", kv.first.c_str(), kv.second.c_str());
    // the first one asks for the password; polkit keeps it for the others
    set_prop(c, path, kAppIface, "AppFilter", g_variant_new("(bas)", (gboolean)f.allowlist, &apps), s, err) &&
        set_prop(c, path, kAppIface, "OarsFilter", g_variant_new("(sa{ss})", "oars-1.1", &oars), s, err) &&
        set_prop(c, path, kAppIface, "AllowUserInstallation", g_variant_new_boolean(f.user_install), s, err) &&
        set_prop(c, path, kAppIface, "AllowSystemInstallation", g_variant_new_boolean(f.system_install), s, err) &&
        set_prop(c, path, kLimitsIface, "DailySchedule", g_variant_new("(uu)", limits.start, limits.end), s, err) &&
        set_prop(c, path, kLimitsIface, "LimitType", g_variant_new_uint32(limits.daily ? 1 : 0), s, err);
  }
  g_object_unref(c);
  return s;
}

const AppFilter &current_user_filter() {
  std::lock_guard<std::mutex> lock(g_mutex);
  // read again now and then: a parent's change reaches a running launcher
  time_t now = time(nullptr);
  if (g_have_current && (g_fixed || now - g_read_at < 30)) return g_current;
  g_have_current = true;
  g_read_at = now;
  if (!installed()) return g_current;
  std::string err;
  GDBusConnection *c = bus(err);
  if (!c) return g_current;
  std::string path;
  Status s = user_path(c, getuid(), path, err);
  if (s == Status::Ok) {
    // no password prompt for one's own filter
    GError *e = nullptr;
    GVariant *r = g_dbus_connection_call_sync(c, "org.freedesktop.Accounts", path.c_str(),
                                              "org.freedesktop.DBus.Properties", "GetAll",
                                              g_variant_new("(s)", kAppIface), G_VARIANT_TYPE("(a{sv})"),
                                              G_DBUS_CALL_FLAGS_NONE, 2000, nullptr, &e);
    if (r) {
      GVariant *d = g_variant_get_child_value(r, 0);
      read_app_filter(d, g_current);
      if (g_variant_n_children(d) == 0) g_current = AppFilter();
      g_variant_unref(d);
      g_variant_unref(r);
    }
    g_clear_error(&e);
  }
  g_object_unref(c);
  return g_current;
}

#else // no GIO: malcontent can't be reached; nothing is filtered

Status load(unsigned, AppFilter &, SessionLimits &, std::string &err) {
  err = _("this build has no D-Bus support");
  return Status::NotInstalled;
}
Status save(unsigned, const AppFilter &, const SessionLimits &, std::string &err) {
  err = _("this build has no D-Bus support");
  return Status::NotInstalled;
}
const AppFilter &current_user_filter() {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_have_current = true;
  return g_current;
}
#endif

void set_current_user_filter(const AppFilter &f) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_current = f;
  g_have_current = g_fixed = true;
}

} // namespace parental
} // namespace fld
