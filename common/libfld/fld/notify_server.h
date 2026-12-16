// The fldesktop notification server: org.freedesktop.Notifications (spec 1.2)
// with its popups, and org.fldesktop.Notifications (the history and do not
// disturb, which fl-panel's bell and fl-settings use). fl-panel runs it; the
// program fl-notifyd runs it when no panel does.
//
// Call notify_server_start() on the FLTK thread after Fl::lock(); it starts
// the GLib thread when needed. Callbacks run on the FLTK thread.
#pragma once
#include <functional>
#include <string>

namespace fld {

struct NotifyServerOptions {
  std::string who = "fl-notifyd"; // in messages on stderr
  // take the name from a server that has it (one that allows replacement)
  bool replace = false;
  // the history is read from here at start and written when it changes, so
  // it outlives a restart of the server ("" keeps it in memory only)
  std::string history_file;
  std::function<void()> on_acquired; // the server owns the name
  std::function<void()> on_lost;     // another server took the name, or no bus
};

// $XDG_RUNTIME_DIR/fldesktop/notify-history.json ("" without XDG_RUNTIME_DIR)
std::string notify_history_file();
void notify_server_start(const NotifyServerOptions &opts);
// whether this process serves org.freedesktop.Notifications now
bool notify_server_owns_name();
// writes the history file now (before the program restarts or exits)
void notify_server_flush();

} // namespace fld
