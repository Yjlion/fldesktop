#include "fld/i18n.h"
#include "keys.h"

#include <cstdlib>
#include <map>

#ifdef FLD_HAVE_SECRET
#include "secret.h"
#endif

namespace aichat {

static const char kSchema[] = "org.fldesktop.AiChat";
static std::map<std::string, std::string> g_session; // when there is no keyring

#ifdef FLD_HAVE_SECRET
static int g_ready = -1;

bool keyring_available() {
  if (g_ready < 0) {
    std::string err;
    g_ready = secret::connect(err) && !secret::default_collection().empty() ? 1 : 0;
  }
  return g_ready == 1;
}

static std::vector<secret::Item> items(const std::string &service) {
  return secret::search({{"xdg:schema", kSchema}, {"service", service}});
}
#else
bool keyring_available() { return false; }
#endif

std::string load_key(const BackendConfig &c) {
  auto s = g_session.find(c.name);
  if (s != g_session.end()) return s->second;
#ifdef FLD_HAVE_SECRET
  if (keyring_available()) {
    for (auto &it : items(c.name)) {
      std::string v, err;
      if (it.locked && !secret::unlock(it.path, err)) continue;
      if (secret::get_secret(it.path, v, err) && !v.empty()) return v;
    }
  }
#endif
  const Preset *p = find_preset(c.preset);
  if (p && *p->key_env) {
    const char *e = getenv(p->key_env);
    if (e && *e) return e;
  }
  return p ? p->default_key : "";
}

bool store_key(const std::string &service, const std::string &key, std::string &err) {
  g_session.erase(service);
#ifdef FLD_HAVE_SECRET
  if (keyring_available()) {
    auto found = items(service);
    if (key.empty()) {
      for (auto &it : found) secret::delete_item(it.path, err);
      return true;
    }
    if (!found.empty()) {
      if (found[0].locked) secret::unlock(found[0].path, err);
      if (secret::set_secret(found[0].path, key, err)) return true;
    }
    std::string coll = secret::default_collection();
    if (!coll.empty() && secret::unlock(coll, err) &&
        secret::create_item(coll, "AI Chat key for " + service, {{"xdg:schema", kSchema}, {"service", service}}, key,
                            err))
      return true;
  } else {
    err = _("there is no keyring");
  }
#else
  err = _("this build has no keyring support");
#endif
  if (!key.empty()) g_session[service] = key;
  return key.empty();
}

void forget_key(const std::string &service) {
  std::string err;
  store_key(service, "", err);
}

void rename_key(const std::string &from, const std::string &to) {
  if (from == to) return;
  BackendConfig c;
  c.name = from;
  c.preset = "custom";
  std::string key = load_key(c), err;
  if (key.empty()) return;
  if (store_key(to, key, err)) forget_key(from);
}

} // namespace aichat
