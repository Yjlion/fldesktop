// fl-files: thumbnails made by thumbnailer programs (videos, documents, ...)
// on a worker thread, one at a time, so that scrolling never waits for them.
#pragma once
#include <ctime>
#include <string>
#include <vector>

#include "thumbs.h"

namespace thumbq {

struct Job {
  const void *view = nullptr; // whose (results for views that went away are dropped)
  unsigned gen = 0;           // the view's thumbnail generation
  std::string path, uri, mime;
  time_t mtime = 0;
  long long file_size = 0;
  int size = 128;             // the cache size (thumbs::cache_size_for)
};
struct Done {
  const void *view = nullptr;
  unsigned gen = 0;
  std::string path;
  std::string png; // the cached thumbnail; empty when none could be made
};

// ~/.cache/thumbnails
const std::string &cache_root();
// the installed thumbnailers (read once)
const std::vector<thumbs::Thumbnailer> &thumbnailers();
// the thumbnailer for a type, through shared-mime-info's aliases
const thumbs::Thumbnailer *thumbnailer_for(const std::string &mime);

// Queues a job; `on_done` runs in the FLTK thread (Fl::awake) after each one.
void push(const Job &job, void (*on_done)(void *));
// Forgets the queued jobs of a view (a new folder, another zoom, closed).
void drop(const void *view);
// The finished jobs since the last call.
std::vector<Done> take();

} // namespace thumbq
