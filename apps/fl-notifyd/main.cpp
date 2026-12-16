// fl-notifyd: the fldesktop notification server as a program of its own.
// fl-panel serves notifications itself (fld/notify_server.h); D-Bus starts
// fl-notifyd when a notification comes while no panel runs, and fl-panel
// takes the name back when it starts.
#include <FL/Fl.H>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "fld/notify_server.h"
#include "fld/theme.h"
#include "fld/util.h"

int main(int argc, char **argv) {
  fld::NotifyServerOptions opts;
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "-r" || a == "--replace") opts.replace = true;
    else if (a == "-h" || a == "--help") {
      printf("Usage: fl-notifyd [--replace]\nShows desktop notifications (org.freedesktop.Notifications).\n");
      return 0;
    }
  }
  fld::init_app("fl-notifyd", argc, argv);
  Fl::lock();
  opts.history_file = fld::notify_history_file();
  // another server (fl-panel) took the name: it has the history from the file
  opts.on_lost = [] {
    fld::notify_server_flush();
    exit(0);
  };
  fld::notify_server_start(opts);
  // stays running without a window
  while (true) Fl::wait(1e20);
  return 0;
}
