#include "tor_util.h"

#include "fld/json.h"
#include "fld/util.h"

namespace tor {

const char *const kSigningKey = "EF6E286DDA85EA2A4BA7DE684E2C6E8793298290";

std::string arch_for(const std::string &machine) {
  if (machine == "x86_64" || machine == "amd64") return "x86_64";
  if (machine == "aarch64" || machine == "arm64") return "aarch64";
  if (machine == "i686" || machine == "i586" || machine == "i386") return "i686";
  return "";
}

std::string download_info_url(const std::string &arch) {
  return "https://aus1.torproject.org/torbrowser/update_3/release/download-linux-" + arch + ".json";
}

static bool tor_https(const std::string &u) {
  return fld::starts_with(u, "https://dist.torproject.org/") || fld::starts_with(u, "https://archive.torproject.org/");
}

bool parse_download_info(const std::string &json, Download &d) {
  fld::Json j;
  if (!fld::Json::parse(json, j) || !j.is_object()) return false;
  d.version = j["version"].as_string();
  d.binary = j["binary"].as_string();
  d.sig = j["sig"].as_string();
  if (d.version.empty() || d.version.find_first_of("/ \n") != std::string::npos) return false;
  return tor_https(d.binary) && tor_https(d.sig) && fld::ends_with(d.binary, ".tar.xz") && d.sig == d.binary + ".asc";
}

std::string file_name(const std::string &url) {
  size_t s = url.rfind('/');
  std::string n = s == std::string::npos ? url : url.substr(s + 1);
  if (n.empty() || n == "." || n == ".." || n.find_first_of("\\\n") != std::string::npos) return "tor-browser.tar.xz";
  return n;
}

bool primary_fingerprint_is(const std::string &colons, const std::string &fpr) {
  for (auto &line : fld::split(colons, '\n')) {
    if (!fld::starts_with(line, "fpr:")) continue;
    auto f = fld::split(line, ':', true);
    return f.size() > 9 && f[9] == fpr;
  }
  return false;
}

} // namespace tor
