// fl-torbrowser helpers (no FLTK: unit tested)
#pragma once
#include <string>

namespace tor {

// The Tor Project's signing key (Tor Browser Developers): releases are
// signed by its signing subkey; a refreshed key must have this fingerprint.
extern const char *const kSigningKey;

// The name the Tor Project uses for a processor (`uname -m`): "x86_64",
// "aarch64" (Raspberry Pi and other arm64 boards) or "i686"; "" when there
// is no Tor Browser for it.
std::string arch_for(const std::string &machine);
// Where the latest release of that build is described (JSON)
std::string download_info_url(const std::string &arch);

struct Download {
  std::string version, binary, sig;
};
// Reads download-linux-<arch>.json. False unless it names a version and an
// https:// tarball and signature on the Tor Project's servers.
bool parse_download_info(const std::string &json, Download &d);
// "tor-browser-linux-x86_64-16.0.4.tar.xz" from the tarball's address
std::string file_name(const std::string &url);
// The fingerprint lines (fpr:::::::::<FPR>:) of `gpg --with-colons` output
// include `fpr` as the key's own (first) fingerprint
bool primary_fingerprint_is(const std::string &colons, const std::string &fpr);

} // namespace tor
