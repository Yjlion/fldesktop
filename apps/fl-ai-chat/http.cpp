#include "fld/i18n.h"
#include "http.h"

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "fld/util.h"

namespace aichat {

static const char kStatusMark[] = "\x1f"
                                  "fl-ai-chat-status:";

std::string curl_quote(const std::string &s) {
  std::string out = "\"";
  for (char c : s) {
    if (c == '\r' || c == '\n') continue; // never a second header
    if (c == '"' || c == '\\') out += '\\';
    if (c == '\t') {
      out += "\\t";
      continue;
    }
    out += c;
  }
  return out + "\"";
}

std::string curl_config(const HttpRequest &r) {
  std::string c = "url = " + curl_quote(r.url) + "\n";
  for (auto &h : r.headers) c += "header = " + curl_quote(h) + "\n";
  return c;
}

std::vector<std::string> curl_args(const HttpRequest &r, const std::string &body_file, const std::string &out_file) {
  std::string proto = r.local ? "=http,https" : "=https";
  std::vector<std::string> a = {"curl",
                                "-sS",
                                "--proto",
                                proto,
                                "--proto-redir",
                                proto,
                                "-L",
                                "--max-time",
                                std::to_string(r.timeout),
                                "--connect-timeout",
                                "30",
                                "-K",
                                "-"};
  if (r.stream) a.push_back("-N");
  if (r.method != "GET" && r.method != "POST") a.insert(a.end(), {"-X", r.method});
  if (!body_file.empty()) {
    a.insert(a.end(), {"--data-binary", "@" + body_file});
    if (r.method == "GET") a.insert(a.end(), {"-X", "POST"});
  }
  for (auto &f : r.form) {
    if (!f.second.empty() && f.second[0] == '@') {
      // the file name quoted, so that ';' and ',' in it are not read as options
      std::string v = f.second.substr(1), type;
      size_t semi = v.rfind(";type=");
      if (semi != std::string::npos) {
        type = v.substr(semi);
        v = v.substr(0, semi);
      }
      std::string q;
      for (char ch : v) {
        if (ch == '"' || ch == '\\') q += '\\';
        q += ch;
      }
      a.insert(a.end(), {"-F", f.first + "=@\"" + q + "\"" + type});
    } else {
      a.insert(a.end(), {"--form-string", f.first + "=" + f.second});
    }
  }
  if (!out_file.empty()) a.insert(a.end(), {"-o", out_file});
  a.insert(a.end(), {"-w", std::string("\n") + kStatusMark + "%{http_code}\n"});
  return a;
}

std::string private_tmp_dir() {
  std::string base = fld::getenv_or("XDG_RUNTIME_DIR", "");
  if (base.empty() || !fld::is_dir(base)) base = fld::cache_home();
  std::string d = base + "/fl-ai-chat";
  fld::mkdir_p(d, 0700);
  chmod(d.c_str(), 0700);
  return d;
}

static std::string temp_file(const char *what) {
  std::string t = private_tmp_dir() + "/" + what + "-XXXXXX";
  std::vector<char> b(t.begin(), t.end());
  b.push_back(0);
  int fd = mkstemp(b.data());
  if (fd < 0) return "";
  close(fd);
  return b.data();
}

void Http::cancel() {
  cancel_ = true;
  pid_t p = pid_;
  if (p > 0) kill(p, SIGTERM);
}

void Http::reset() { cancel_ = false; }

HttpResponse Http::run(const HttpRequest &r, const std::function<void(const std::string &)> &on_line) {
  HttpResponse resp;
  if (cancel_) {
    resp.cancelled = true;
    return resp;
  }
  if (!r.local && r.url.compare(0, 7, "http://") == 0) {
    resp.error = _("The address must start with https://: plain HTTP is only for servers on this computer or network.");
    resp.refused = true;
    return resp;
  }
  std::string body_file, out_file;
  if (!r.body.empty()) {
    body_file = temp_file("body");
    if (body_file.empty() || !fld::write_file(body_file, r.body)) {
      resp.error = _("a temporary file could not be written");
      if (!body_file.empty()) unlink(body_file.c_str());
      return resp;
    }
  }
  bool to_file = !r.output.empty();
  if (!r.stream) out_file = to_file ? r.output : temp_file("reply");
  std::vector<std::string> argv = curl_args(r, body_file, out_file);
  std::string config = curl_config(r);

  // made before fork(): the child of a threaded program may not allocate
  std::vector<char *> args;
  for (auto &s : argv) args.push_back(const_cast<char *>(s.c_str()));
  args.push_back(nullptr);
  signal(SIGPIPE, SIG_IGN);

  int in[2], out[2], err[2];
  if (pipe(in) < 0) return resp;
  if (pipe(out) < 0) {
    close(in[0]);
    close(in[1]);
    return resp;
  }
  if (pipe(err) < 0) {
    for (int fd : {in[0], in[1], out[0], out[1]}) close(fd);
    return resp;
  }
  pid_t pid = fork();
  if (pid == 0) {
    dup2(in[0], 0);
    dup2(out[1], 1);
    dup2(err[1], 2);
    for (int fd : {in[0], in[1], out[0], out[1], err[0], err[1]}) close(fd);
    for (int fd = 3; fd < 1024; fd++) close(fd);
    execvp("curl", args.data());
    _exit(127);
  }
  close(in[0]);
  close(out[1]);
  close(err[1]);
  if (pid < 0) {
    for (int fd : {in[1], out[0], err[0]}) close(fd);
    resp.error = _("curl could not be started");
    return resp;
  }
  pid_ = pid;
  if (cancel_) kill(pid, SIGTERM);
  // the config is small: it fits in the pipe
  if (write(in[1], config.data(), config.size()) < 0) {}
  close(in[1]);

  std::string pending, errs;
  auto line = [&](const std::string &l) {
    if (fld::starts_with(l, kStatusMark)) {
      resp.status = atoi(l.c_str() + strlen(kStatusMark));
      return;
    }
    if (resp.body.size() < (1u << 20)) resp.body += l + "\n";
    if (on_line) on_line(l);
  };
  struct pollfd fds[2] = {{out[0], POLLIN, 0}, {err[0], POLLIN, 0}};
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
        if (errs.size() < 4096) errs.append(buf, n);
        continue;
      }
      pending.append(buf, n);
      size_t nl;
      while ((nl = pending.find('\n')) != std::string::npos) {
        std::string l = pending.substr(0, nl);
        if (!l.empty() && l.back() == '\r') l.pop_back();
        pending.erase(0, nl + 1);
        line(l);
      }
    }
  }
  if (!pending.empty()) line(pending);
  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
  pid_ = 0;
  if (!body_file.empty()) unlink(body_file.c_str());
  if (!r.stream) {
    resp.body.clear();
    if (!to_file) {
      fld::read_file(out_file, resp.body, 512u << 20);
      unlink(out_file.c_str());
    }
  }
  if (cancel_) resp.cancelled = true;
  if (resp.status == 0 && !resp.cancelled) {
    std::string e = fld::trim(errs);
    if (fld::starts_with(e, "curl: ")) e = e.substr(6);
    if (WIFEXITED(status) && WEXITSTATUS(status) == 127) e = _("curl is not installed");
    resp.error = e.empty() ? _("the server did not answer") : e;
  }
  return resp;
}

bool SseParser::feed(const std::string &line) {
  if (line.empty()) {
    if (!have_) return false;
    event = ev_.empty() ? "message" : ev_;
    data = data_;
    ev_.clear();
    data_.clear();
    have_ = false;
    return true;
  }
  if (line[0] == ':') return false; // a comment (keep-alive)
  size_t colon = line.find(':');
  std::string field = line.substr(0, colon), value = colon == std::string::npos ? "" : line.substr(colon + 1);
  if (!value.empty() && value[0] == ' ') value.erase(0, 1);
  if (field == "event")
    ev_ = value;
  else if (field == "data") {
    if (have_) data_ += "\n";
    data_ += value;
    have_ = true;
  }
  return false;
}

bool SseParser::finish() { return feed(""); }

} // namespace aichat
