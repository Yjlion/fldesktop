// Handing files to a program that is already running, so they open as tabs
// in its window instead of in a second window.
//
// The running program listens on $XDG_RUNTIME_DIR/fldesktop/<app>.sock (a
// Unix socket, mode 0600 in a 0700 folder); a second start sends its
// arguments there and exits.
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace fld {

// Sends `args` to a running `app` of this user. True if it took them.
bool send_to_running(const std::string &app, const std::vector<std::string> &args);
// Listens for later starts of `app`: `on_args` runs in the FLTK thread with
// what each sent. Returns false when another process already listens.
bool listen_for_instances(const std::string &app, std::function<void(const std::vector<std::string> &)> on_args);
// The socket's path (for tests)
std::string instance_socket(const std::string &app);

} // namespace fld
