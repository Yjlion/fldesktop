#include "proc.h"

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

#include "fld/util.h"

namespace yt {

Run run(const std::vector<std::string> &argv, const std::function<void(const std::string &)> &on_line,
        std::atomic<pid_t> *pid_out, size_t max_out) {
  Run r;
  if (argv.empty()) return r;
  int o[2], e[2];
  if (pipe2(o, O_CLOEXEC) < 0) return r;
  if (pipe2(e, O_CLOEXEC) < 0) {
    close(o[0]);
    close(o[1]);
    return r;
  }
  pid_t pid = fork();
  if (pid < 0) {
    close(o[0]);
    close(o[1]);
    close(e[0]);
    close(e[1]);
    return r;
  }
  if (pid == 0) {
    dup2(o[1], 1);
    dup2(e[1], 2);
    int devnull = open("/dev/null", O_RDONLY);
    if (devnull >= 0) dup2(devnull, 0);
    setpgid(0, 0); // stopping it stops what it starts (ffmpeg)
    std::vector<char *> args;
    for (auto &a : argv) args.push_back(const_cast<char *>(a.c_str()));
    args.push_back(nullptr);
    execvp(args[0], args.data());
    _exit(127);
  }
  close(o[1]);
  close(e[1]);
  if (pid_out) *pid_out = pid;
  std::string pending;
  bool too_much = false;
  pollfd fds[2] = {{o[0], POLLIN, 0}, {e[0], POLLIN, 0}};
  int open_fds = 2;
  char buf[16384];
  while (open_fds > 0) {
    if (poll(fds, 2, -1) < 0) {
      if (errno == EINTR) continue;
      break;
    }
    for (int i = 0; i < 2; i++) {
      if (fds[i].fd < 0 || !(fds[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
      ssize_t n = read(fds[i].fd, buf, sizeof buf);
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) {
        close(fds[i].fd);
        fds[i].fd = -1;
        open_fds--;
        continue;
      }
      if (i == 1) {
        if (r.err.size() < (1u << 20)) r.err.append(buf, n);
        continue;
      }
      if (r.out.size() + n > max_out) {
        // far more than any answer: stop it rather than keep a part of it
        kill(-pid, SIGKILL);
        kill(pid, SIGKILL);
        too_much = true;
        r.out.clear();
        for (auto &f : fds)
          if (f.fd >= 0) close(f.fd), f.fd = -1;
        open_fds = 0;
        break;
      }
      r.out.append(buf, n);
      if (on_line) {
        pending.append(buf, n);
        if (pending.size() > (1u << 20)) pending.clear(); // no line is that long
        size_t nl;
        while ((nl = pending.find_first_of("\r\n")) != std::string::npos) {
          std::string line = pending.substr(0, nl);
          pending.erase(0, nl + 1);
          if (!line.empty()) on_line(line);
        }
      }
    }
  }
  if (on_line && !pending.empty()) on_line(pending);
  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  if (pid_out) *pid_out = 0;
  r.status = WIFEXITED(status) && !too_much ? WEXITSTATUS(status) : -1;
  if (too_much) r.err += "\nERROR: the answer was too long\n";
  return r;
}

std::string error_line(const std::string &err) {
  std::string last;
  for (auto &l : fld::split(err, '\n')) {
    std::string t = fld::trim(l);
    if (fld::starts_with(t, "ERROR: ")) return t.substr(7);
    if (!t.empty() && !fld::starts_with(t, "WARNING:")) last = t;
  }
  return last;
}

} // namespace yt
