#include "fld/single_instance.h"

#include <FL/Fl.H>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "fld/util.h"

namespace fld {

std::string instance_socket(const std::string &app) {
  std::string dir = getenv_or("XDG_RUNTIME_DIR", "");
  if (dir.empty()) return "";
  dir += "/fldesktop";
  mkdir(dir.c_str(), 0700);
  struct stat st;
  // only our own private folder (not a link or someone else's)
  if (lstat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != getuid()) return "";
  return dir + "/" + app + ".sock";
}

static bool fill_addr(const std::string &path, sockaddr_un &a) {
  if (path.empty() || path.size() >= sizeof a.sun_path) return false;
  memset(&a, 0, sizeof a);
  a.sun_family = AF_UNIX;
  memcpy(a.sun_path, path.c_str(), path.size());
  return true;
}

bool send_to_running(const std::string &app, const std::vector<std::string> &args) {
  sockaddr_un a;
  if (!fill_addr(instance_socket(app), a)) return false;
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return false;
  if (connect(fd, (sockaddr *)&a, sizeof a) != 0) {
    close(fd);
    return false;
  }
  // the arguments, each ended by a NUL; then the answer: one byte
  std::string msg;
  for (auto &s : args) msg += s + '\0';
  bool ok = true;
  for (size_t off = 0; ok && off < msg.size();) {
    ssize_t n = write(fd, msg.data() + off, msg.size() - off);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) ok = false;
    else off += (size_t)n;
  }
  shutdown(fd, SHUT_WR);
  char reply = 0;
  if (ok) {
    pollfd p{fd, POLLIN, 0};
    ok = poll(&p, 1, 3000) == 1 && read(fd, &reply, 1) == 1 && reply == 'k';
  }
  close(fd);
  return ok;
}

namespace {

struct Listener {
  int fd;
  std::function<void(const std::vector<std::string> &)> cb;
};

void client_cb(int fd, void *data) {
  Listener *l = (Listener *)data;
  // a short message from a local program of this user: read it whole
  std::string buf;
  char tmp[4096];
  for (;;) {
    pollfd p{fd, POLLIN, 0};
    if (poll(&p, 1, 2000) != 1) break;
    ssize_t n = read(fd, tmp, sizeof tmp);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) break;
    buf.append(tmp, (size_t)n);
    if (buf.size() > (1 << 20)) break;
  }
  std::vector<std::string> args;
  size_t start = 0;
  for (size_t i = 0; i < buf.size(); i++)
    if (buf[i] == '\0') {
      args.push_back(buf.substr(start, i - start));
      start = i + 1;
    }
  ssize_t w = write(fd, "k", 1);
  (void)w;
  close(fd);
  l->cb(args);
}

void accept_cb(int fd, void *data) {
  int c = accept4(fd, nullptr, nullptr, SOCK_CLOEXEC);
  if (c < 0) return;
  // the same user only
  struct ucred cr;
  socklen_t len = sizeof cr;
  if (getsockopt(c, SOL_SOCKET, SO_PEERCRED, &cr, &len) != 0 || cr.uid != getuid()) {
    close(c);
    return;
  }
  client_cb(c, data);
}

} // namespace

bool listen_for_instances(const std::string &app, std::function<void(const std::vector<std::string> &)> on_args) {
  std::string path = instance_socket(app);
  sockaddr_un a;
  if (!fill_addr(path, a)) return false;
  // a socket nobody answers on is left from a program that ended
  int probe = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (probe >= 0) {
    bool live = connect(probe, (sockaddr *)&a, sizeof a) == 0;
    close(probe);
    if (live) return false;
  }
  unlink(path.c_str());
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
  if (fd < 0) return false;
  mode_t old = umask(0177);
  int r = bind(fd, (sockaddr *)&a, sizeof a);
  umask(old);
  if (r != 0 || listen(fd, 4) != 0) {
    close(fd);
    return false;
  }
  Listener *l = new Listener{fd, std::move(on_args)}; // lives as long as the program
  Fl::add_fd(fd, FL_READ, accept_cb, l);
  return true;
}

} // namespace fld
