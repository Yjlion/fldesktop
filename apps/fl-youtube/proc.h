// fl-youtube: running yt-dlp and curl in a thread: their output, what they
// said went wrong, each line as it comes (download progress), and a way to
// stop them.
#pragma once
#include <atomic>
#include <functional>
#include <string>
#include <sys/types.h>
#include <vector>

namespace yt {

struct Run {
  std::string out, err; // standard output and error
  int status = -1;      // the exit status; -1 when it could not run or was stopped
};

// Blocking. on_line gets each line of standard output; *pid is the
// process's while it runs (0 after), so another thread can stop it.
Run run(const std::vector<std::string> &argv, const std::function<void(const std::string &)> &on_line = nullptr,
        std::atomic<pid_t> *pid = nullptr, size_t max_out = 64u << 20);
// The last line of an error output that says something ("ERROR: ...")
std::string error_line(const std::string &err);

} // namespace yt
