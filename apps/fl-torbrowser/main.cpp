// fl-torbrowser: installs Tor Browser from the Tor Project for this user and
// starts it. Tor Browser is not in Debian or Arch (and should not be
// repackaged: it updates itself), so this fetches the release for this
// processor, checks its OpenPGP signature against the Tor Browser
// Developers' key, and unpacks it into ~/.local/share/fldesktop/torbrowser.
// Once it is there, the launcher entry starts it straight away.
#include "fld/i18n.h"
#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Progress.H>
#include <FL/fl_ask.H>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include "fld/ini.h"
#include "fld/theme.h"
#include "fld/util.h"
#include "fld/widgets.h"
#include "tor_util.h"

#ifndef FLD_TORBROWSER_KEYRING
#define FLD_TORBROWSER_KEYRING "/usr/share/fldesktop/torbrowser-keyring.gpg"
#endif

namespace {

std::string base_dir() { return fld::data_home() + "/fldesktop/torbrowser"; }
std::string install_dir() { return base_dir() + "/tor-browser"; }
std::string launcher() { return install_dir() + "/Browser/start-tor-browser"; }
std::string state_path() { return base_dir() + "/installed.ini"; }
// a key fetched again when the shipped one no longer verifies (a new subkey)
std::string user_keyring() { return base_dir() + "/keyring.gpg"; }

std::string shipped_keyring() {
  const char *k = getenv("FLD_TORBROWSER_KEYRING");
  return k && *k ? k : FLD_TORBROWSER_KEYRING;
}

bool installed() { return access(launcher().c_str(), X_OK) == 0; }

std::string installed_version() {
  fld::Ini ini;
  ini.load(state_path());
  return ini.get("TorBrowser", "Version", "");
}

std::string machine() {
  struct utsname u;
  return uname(&u) == 0 ? u.machine : "";
}

// Starts Tor Browser and leaves: it detaches from us
[[noreturn]] void start_browser() {
  setenv("MOZ_ENABLE_WAYLAND", "1", 0);
  std::string l = launcher();
  if (chdir(fld::dirname(l).c_str()) != 0) {}
  execl(l.c_str(), l.c_str(), "--detach", (char *)nullptr);
  fprintf(stderr, "fl-torbrowser: cannot start %s: %s\n", l.c_str(), strerror(errno));
  _exit(1);
}

int run(const std::vector<std::string> &argv) {
  std::string out;
  return fld::run_capture(argv, out);
}

// ---- the installation (a thread) ----------------------------------------------

struct Job {
  std::mutex mu;
  std::string status, error;
  std::string file;          // the tarball being downloaded
  long long size = 0;        // its length, when the server said
  std::atomic<bool> running{false}, done{false}, ok{false};
};
Job g_job;

void set_status(const std::string &s) {
  std::lock_guard<std::mutex> l(g_job.mu);
  g_job.status = s;
}

bool fail(const std::string &e) {
  std::lock_guard<std::mutex> l(g_job.mu);
  g_job.error = e;
  return false;
}

bool fetch_text(const std::string &url, std::string &out) {
  return fld::run_capture({"curl", "-fsSL", "--proto", "=https", "--max-time", "60", "--retry", "2", url}, out) == 0;
}

// gpgv against the shipped key, and the refreshed one when there is one
bool signature_ok(const std::string &sig, const std::string &file) {
  for (const std::string &k : {shipped_keyring(), user_keyring()}) {
    if (!fld::file_exists(k)) continue;
    if (run({"gpgv", "--keyring", k, sig, file}) == 0) return true;
  }
  return false;
}

// The Tor Project signs with a subkey that changes every few years: fetch the
// key again by its fingerprint and keep it only if it is the same key
bool refresh_key() {
  if (fld::which("gpg").empty()) return false;
  std::string home = base_dir() + "/gnupg.tmp";
  run({"rm", "-rf", home});
  fld::mkdir_p(home, 0700);
  std::string key;
  bool ok = fetch_text(std::string("https://keys.openpgp.org/vks/v1/by-fingerprint/") + tor::kSigningKey, key) &&
            !key.empty();
  if (ok) {
    std::string out;
    ok = fld::run_capture_input({"gpg", "--homedir", home, "--batch", "--import"}, key, out) == 0;
  }
  std::string colons;
  ok = ok && fld::run_capture({"gpg", "--homedir", home, "--batch", "--with-colons", "--fingerprint", tor::kSigningKey},
                              colons) == 0 &&
       tor::primary_fingerprint_is(colons, tor::kSigningKey);
  if (ok) {
    std::string exported;
    ok = fld::run_capture({"gpg", "--homedir", home, "--batch", "--export", tor::kSigningKey}, exported) == 0 &&
         !exported.empty() && fld::write_file(user_keyring(), exported);
  }
  run({"rm", "-rf", home});
  return ok;
}

bool install_thread() {
  std::string arch = tor::arch_for(machine());
  if (arch.empty()) return fail("The Tor Project makes no Tor Browser for this processor (" + machine() + ").");
  for (const char *tool : {"curl", "gpgv", "tar", "xz"})
    if (fld::which(tool).empty()) return fail(std::string(tool) + " is not installed.");
  set_status(_("Finding the latest release…"));
  std::string json;
  if (!fetch_text(tor::download_info_url(arch), json)) return fail("The Tor Project's server could not be reached.");
  tor::Download d;
  if (!tor::parse_download_info(json, d)) return fail("The Tor Project's release information could not be read.");
  fld::mkdir_p(base_dir(), 0700);
  std::string dl = base_dir() + "/download";
  run({"rm", "-rf", dl});
  fld::mkdir_p(dl, 0700);
  std::string file = dl + "/" + tor::file_name(d.binary), sig = file + ".asc";
  // the length, for the progress bar
  std::string head;
  if (fld::run_capture({"curl", "-fsSIL", "--proto", "=https", "--max-time", "30", d.binary}, head) == 0)
    for (auto &line : fld::split(head, '\n'))
      if (fld::starts_with(fld::lower(line), "content-length:")) {
        std::lock_guard<std::mutex> l(g_job.mu);
        g_job.size = atoll(line.substr(15).c_str());
      }
  {
    std::lock_guard<std::mutex> l(g_job.mu);
    g_job.file = file;
  }
  set_status(fld::format(_("Downloading Tor Browser %s…"), {d.version}));
  if (run({"curl", "-fsSL", "--proto", "=https", "--retry", "2", "-o", file, d.binary}) != 0 ||
      run({"curl", "-fsSL", "--proto", "=https", "--retry", "2", "-o", sig, d.sig}) != 0)
    return fail("The download failed.");
  {
    std::lock_guard<std::mutex> l(g_job.mu);
    g_job.file.clear();
  }
  set_status(_("Checking the signature…"));
  if (!signature_ok(sig, file) && !(refresh_key() && signature_ok(sig, file))) {
    run({"rm", "-rf", dl});
    return fail("The download is not signed by the Tor Browser Developers' key, so it was not installed.");
  }
  set_status(_("Unpacking…"));
  std::string fresh = base_dir() + "/new";
  run({"rm", "-rf", fresh});
  fld::mkdir_p(fresh, 0700);
  if (run({"tar", "-xJf", file, "-C", fresh, "--no-same-owner"}) != 0 ||
      access((fresh + "/tor-browser/Browser/start-tor-browser").c_str(), X_OK) != 0) {
    run({"rm", "-rf", fresh, dl});
    return fail("The download could not be unpacked.");
  }
  // swapped in at once; the old copy (and its profile) is kept until then
  std::string old = base_dir() + "/old";
  run({"rm", "-rf", old});
  if (fld::is_dir(install_dir()) && rename(install_dir().c_str(), old.c_str()) != 0)
    return fail("The old Tor Browser could not be replaced.");
  if (rename((fresh + "/tor-browser").c_str(), install_dir().c_str()) != 0) {
    rename(old.c_str(), install_dir().c_str());
    return fail("Tor Browser could not be installed in " + install_dir() + ".");
  }
  run({"rm", "-rf", fresh, dl, old});
  fld::Ini ini;
  ini.set("TorBrowser", "Version", d.version);
  ini.set("TorBrowser", "Arch", arch);
  ini.save(state_path());
  set_status(fld::format(_("Tor Browser %s is installed."), {d.version}));
  return true;
}

// ---- the window ---------------------------------------------------------------

Fl_Double_Window *g_win;
Fl_Box *g_text, *g_status;
Fl_Progress *g_progress;
Fl_Button *g_install, *g_remove, *g_start;

void update_buttons() {
  bool busy = g_job.running;
  bool have = installed();
  g_install->label(have ? _("Reinstall") : _("Install"));
  busy ? g_install->deactivate() : g_install->activate();
  (have && !busy) ? g_remove->activate() : g_remove->deactivate();
  (have && !busy) ? g_start->activate() : g_start->deactivate();
  std::string v = installed_version();
  if (!busy && have && g_status->label() && !*g_status->label())
    g_status->copy_label(("Installed" + (v.empty() ? std::string() : ": version " + v)).c_str());
  g_win->redraw();
}

void poll_cb(void *) {
  std::string status, error, file;
  long long size;
  {
    std::lock_guard<std::mutex> l(g_job.mu);
    status = g_job.status;
    error = g_job.error;
    file = g_job.file;
    size = g_job.size;
  }
  if (!status.empty()) g_status->copy_label(status.c_str());
  if (!file.empty() && size > 0) {
    struct stat st;
    double got = stat(file.c_str(), &st) == 0 ? (double)st.st_size : 0;
    g_progress->value((float)std::min(100.0, got * 100.0 / size));
    char b[64];
    snprintf(b, sizeof b, "%.0f of %.0f MB", got / 1e6, size / 1e6);
    g_progress->copy_label(b);
  }
  if (g_job.done) {
    g_job.running = false;
    g_job.done = false;
    g_progress->value(g_job.ok ? 100 : 0);
    g_progress->label(nullptr);
    if (!g_job.ok) g_status->copy_label(error.c_str());
    update_buttons();
    return;
  }
  Fl::repeat_timeout(0.2, poll_cb);
}

void start_install() {
  if (g_job.running) return;
  {
    std::lock_guard<std::mutex> l(g_job.mu);
    g_job.status.clear();
    g_job.error.clear();
    g_job.file.clear();
    g_job.size = 0;
  }
  g_job.running = true;
  g_job.done = false;
  update_buttons();
  std::thread([] {
    g_job.ok = install_thread();
    g_job.done = true;
    Fl::awake();
  }).detach();
  Fl::add_timeout(0.2, poll_cb);
}

void remove_install() {
  if (fl_choice("%s", _("Remove Tor Browser and its settings, bookmarks and history?"), _("Cancel"), _("Remove"), nullptr) != 1)
    return;
  run({"rm", "-rf", base_dir()});
  g_status->label(_("Tor Browser was removed."));
  update_buttons();
}

int show_window(bool install_now) {
  const fld::Palette &p = fld::palette();
  const int W = 520, H = 250;
  g_win = new Fl_Double_Window(W, H, _("Tor Browser"));
  Fl_Box *title = new Fl_Box(20, 16, W - 40, 30, _("Tor Browser"));
  title->labelfont(FL_HELVETICA_BOLD);
  title->labelsize(FL_NORMAL_SIZE + 4);
  title->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT);
  g_text = new Fl_Box(20, 50, W - 40, 70,
                      _("Browse privately through the Tor network. Tor Browser comes from the Tor Project: it is "
                      "downloaded for you (about 110 MB), its signature is checked, and it then keeps itself up "
                      "to date. It is installed for you only."));
  g_text->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT | FL_ALIGN_TOP | FL_ALIGN_WRAP);
  g_status = new Fl_Box(20, 122, W - 40, 24, "");
  g_status->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT | FL_ALIGN_CLIP);
  g_status->labelcolor(p.fg_dim);
  g_progress = new Fl_Progress(20, 150, W - 40, 20);
  g_progress->minimum(0);
  g_progress->maximum(100);
  g_progress->selection_color(p.accent);
  g_progress->labelsize(11);
  int by = H - 50;
  g_remove = new Fl_Button(20, by, 100, 32, _("Remove"));
  g_remove->callback([](Fl_Widget *, void *) { remove_install(); });
  g_install = new Fl_Button(W - 20 - 120 - 8 - 120, by, 120, 32, _("Install"));
  g_install->callback([](Fl_Widget *, void *) { start_install(); });
  g_start = new fld::ReturnButton(W - 20 - 120, by, 120, 32, _("Start"));
  g_start->callback([](Fl_Widget *, void *) {
    if (installed()) start_browser();
  });
  g_win->end();
  g_win->callback([](Fl_Widget *w, void *) {
    if (g_job.running &&
        fl_choice("%s", _("Tor Browser is still being installed. Stop?"), _("Continue"), _("Stop"), nullptr) != 1)
      return;
    if (g_job.running) _exit(0); // the thread's curl is killed with us
    w->hide();
  });
  fld::set_window_icon(g_win, "fl-torbrowser");
  update_buttons();
  g_win->show();
  if (install_now) start_install();
  return Fl::run();
}

} // namespace

int main(int argc, char **argv) {
  bool setup = false, remove = false;
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "-h" || a == "--help") {
      printf("Usage: fl-torbrowser [--setup | --remove]\n"
             "Starts Tor Browser, installing it first (for this user) when it is not there.\n"
             "  --setup   reinstall or remove it\n"
             "  --remove  ask to remove it\n");
      return 0;
    }
    if (a == "--setup") setup = true;
    if (a == "--remove") setup = remove = true;
  }
  if (!setup && installed()) start_browser();
  fld::init_app("fl-torbrowser", argc, argv);
  Fl::lock();
  if (remove && installed()) {
    if (fl_choice("%s", _("Remove Tor Browser and its settings, bookmarks and history?"), _("Cancel"), _("Remove"), nullptr) == 1)
      run({"rm", "-rf", base_dir()});
    return 0;
  }
  return show_window(false);
}
