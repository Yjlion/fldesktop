#include "thumb_queue.h"

#include <FL/Fl.H>
#include <sys/stat.h>
#include <unistd.h>

#include <condition_variable>
#include <cstdio>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

#include "fld/util.h"

namespace thumbq {
namespace {
std::mutex g_mu;
std::condition_variable g_cv;
std::deque<Job> g_jobs;
std::vector<Done> g_done;
void (*g_on_done)(void *) = nullptr;
bool g_started = false;

Done run(const Job &j) {
  Done d{j.view, j.gen, j.path, ""};
  const thumbs::Thumbnailer *t = thumbnailer_for(j.mime);
  if (!t) return d;
  std::string out = thumbs::cache_path(cache_root(), j.uri, j.size);
  // another tab may have made it meanwhile
  if (thumbs::cache_valid(out, j.uri, j.mtime)) { d.png = out; return d; }
  std::string dir = fld::dirname(out);
  fld::mkdir_p(dir, 0700);
  static unsigned n = 0;
  std::string tmp = dir + "/.fl-files-" + std::to_string(getpid()) + "-" + std::to_string(++n) + ".png";
  int rc = thumbs::run_with_timeout(thumbs::expand_exec(t->exec, j.path, j.uri, tmp, j.size), 10);
  struct stat st;
  if (rc == 0 && stat(tmp.c_str(), &st) == 0 && st.st_size > 0 &&
      thumbs::set_thumb_text(tmp, j.uri, j.mtime, j.file_size) && rename(tmp.c_str(), out.c_str()) == 0) {
    d.png = out;
    return d;
  }
  unlink(tmp.c_str());
  // not again until the file changes (a time-out may just be a busy moment)
  if (rc != -2) thumbs::write_fail_mark(thumbs::fail_path(cache_root(), j.uri), j.uri, j.mtime);
  return d;
}

void worker() {
  for (;;) {
    Job j;
    {
      std::unique_lock<std::mutex> l(g_mu);
      g_cv.wait(l, [] { return !g_jobs.empty(); });
      j = g_jobs.front();
      g_jobs.pop_front();
    }
    Done d = run(j);
    void (*cb)(void *);
    {
      std::lock_guard<std::mutex> l(g_mu);
      g_done.push_back(std::move(d));
      cb = g_on_done;
    }
    if (cb) Fl::awake(cb, nullptr);
  }
}
} // namespace

const std::string &cache_root() {
  static const std::string r = fld::cache_home() + "/thumbnails";
  return r;
}

const std::vector<thumbs::Thumbnailer> &thumbnailers() {
  // read in the FLTK thread before the worker starts, then never changed
  static const std::vector<thumbs::Thumbnailer> v = thumbs::load_thumbnailers(fld::data_dirs());
  return v;
}

const thumbs::Thumbnailer *thumbnailer_for(const std::string &mime) {
  // read in the FLTK thread before the worker starts, then never changed
  static const std::map<std::string, std::string> aliases = thumbs::load_mime_aliases(fld::data_dirs());
  return thumbs::find_thumbnailer(thumbnailers(), mime, &aliases);
}

void push(const Job &job, void (*on_done)(void *)) {
  thumbnailer_for(job.mime);
  std::lock_guard<std::mutex> l(g_mu);
  g_on_done = on_done;
  for (auto &q : g_jobs)
    if (q.view == job.view && q.path == job.path && q.gen == job.gen) return;
  g_jobs.push_back(job);
  if (!g_started) {
    g_started = true;
    Fl::lock(); // Fl::awake() from the worker needs FLTK's thread support
    Fl::unlock();
    std::thread(worker).detach();
  }
  g_cv.notify_one();
}

void drop(const void *view) {
  std::lock_guard<std::mutex> l(g_mu);
  for (auto it = g_jobs.begin(); it != g_jobs.end();)
    it = it->view == view ? g_jobs.erase(it) : it + 1;
}

std::vector<Done> take() {
  std::lock_guard<std::mutex> l(g_mu);
  std::vector<Done> v;
  v.swap(g_done);
  return v;
}

} // namespace thumbq
