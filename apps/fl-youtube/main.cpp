// fl-youtube: a YouTube viewer. It searches and lists videos, channels and
// playlists with the media player's own yt-dlp and QuickJS-ng (kept up to
// date by fl-media-player), plays them in fl-media-player, downloads them,
// and follows channels without an account (their public feeds), with a
// history of what was watched.
#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Hold_Browser.H>
#include <FL/Fl_Image.H>
#include <FL/Fl_Progress.H>
#include <FL/Fl_Text_Buffer.H>
#include <FL/Fl_Text_Display.H>
#include <FL/fl_ask.H>
#include <FL/fl_draw.H>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <csignal>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

#include "fld/i18n.h"
#include "fld/icons.h"
#include "fld/menus.h"
#include "fld/mime.h"
#include "fld/theme.h"
#include "fld/util.h"
#include "fld/widgets.h"
#include "grid_view.h"
#include "proc.h"
#include "webhelpers.h"
#include "yt_util.h"

namespace {

// ---- where things are -------------------------------------------------------------

std::string config_path() { return fld::fld_config_dir() + "/youtube.ini"; }
std::string data_dir() { return fld::data_home() + "/fldesktop/youtube"; }
std::string cache_dir() { return fld::cache_home() + "/fldesktop/youtube"; }
std::string history_path() { return data_dir() + "/history.json"; }

std::string folder(const char *key, const char *fallback) {
  std::string d = fld::user_dir(key);
  if (d.empty()) d = fld::home_dir() + "/" + fallback;
  return d;
}

// ---- what is shown ------------------------------------------------------------------

struct View {
  enum Kind { Home, History, Search, List, Video } kind = Home;
  std::string target; // the words searched for, or the page
  int count = 0;      // how many to list
  yt::Video video;
};

struct Download {
  yt::Video video;
  bool audio = false;
};

struct State {
  std::vector<View> stack;
  std::vector<yt::Sub> subs;
  std::vector<yt::Video> history;
  yt::Listing listing; // what the grid shows
  yt::Video page;      // the video page's video
  int gen = 0;         // results for an older view are dropped
  bool waiting_helpers = false;
  // thumbnails: id (or "hq:id") → picture
  std::map<std::string, Fl_Image *> thumbs;
  std::set<std::string> asked;
  std::mutex mu;
  std::condition_variable cv;
  std::deque<std::string> queue;
  // downloads, one at a time
  std::deque<Download> downloads;
  bool downloading = false;
  std::atomic<pid_t> dl_pid{0};
  std::atomic<bool> dl_cancel{false};
  std::string last_saved_dir;
} S;

Fl_Double_Window *g_win;
fld::FlatButton *g_back;
fld::SearchInput *g_search;
Fl_Hold_Browser *g_side;
Fl_Group *g_list_group;
Fl_Box *g_heading;
Fl_Button *g_play_all, *g_subscribe, *g_refresh;
VideoGrid *g_grid;
class VideoPage;
VideoPage *g_page;
Fl_Box *g_status;
Fl_Progress *g_progress;
Fl_Button *g_cancel, *g_show;

void go(const View &v, bool push = true);
void reload();
void refresh_side();
void open_video(const yt::Video &v);
void page_thumb_changed();

void set_status(const std::string &s) {
  g_status->copy_label(fld::escape_at(s).c_str());
  g_status->redraw();
}

// Runs f in a thread, then done(result) in the FLTK thread
template <class R> void in_thread(std::function<R()> f, std::function<void(R &)> done) {
  struct Box {
    R r;
    std::function<void(R &)> done;
  };
  std::thread([f, done] {
    Box *b = new Box{f(), done};
    Fl::awake(
        [](void *d) {
          Box *b = (Box *)d;
          b->done(b->r);
          delete b;
        },
        b);
  }).detach();
}

// ---- yt-dlp -------------------------------------------------------------------------

// The media player's yt-dlp is fetched on first use (then kept up to
// date); then() runs once it is there
struct Waiting {
  std::function<void()> then;
};

void wait_cb(void *d) {
  if (webhelpers::updating()) {
    Fl::repeat_timeout(0.5, wait_cb, d);
    return;
  }
  std::unique_ptr<Waiting> w((Waiting *)d);
  S.waiting_helpers = false;
  if (webhelpers::ytdlp_command().empty()) {
    g_grid->message(_("yt-dlp is needed to find videos, and it could not be installed."));
    return;
  }
  set_status("");
  if (w->then) w->then();
}

void wait_for_update(std::function<void()> then) { Fl::add_timeout(0.5, wait_cb, new Waiting{then}); }

bool helpers_ready(std::function<void()> then) {
  if (!webhelpers::ytdlp_command().empty()) return true;
  if (!webhelpers::load_state().manage) {
    set_status(_("yt-dlp is not installed. Install it, or let the media player keep its own (its Settings, Web "
                 "Videos)."));
    return false;
  }
  if (S.waiting_helpers) return false;
  S.waiting_helpers = true;
  set_status(_("Getting yt-dlp and QuickJS-ng (once, about 20 MB)…"));
  if (!webhelpers::updating()) webhelpers::update([](bool, bool, const std::string &msg) {
    if (webhelpers::ytdlp_command().empty()) set_status(fld::format(_("yt-dlp could not be installed: %s"), {msg}));
  });
  wait_for_update(then);
  return false;
}

std::vector<std::string> ytdlp(const std::vector<std::string> &args) {
  std::vector<std::string> c = webhelpers::ytdlp_command();
  if (c.empty()) return c;
  c.insert(c.end(), args.begin(), args.end());
  return c;
}

// ---- thumbnails ---------------------------------------------------------------------

void thumb_ready(void *d) {
  std::unique_ptr<std::string> key((std::string *)d);
  bool hq = fld::starts_with(*key, "hq:");
  std::string id = hq ? key->substr(3) : *key;
  std::string path = cache_dir() + "/thumbs/" + id + (hq ? "-hq" : "") + ".jpg";
  Fl_Image *img = fld::load_image(path);
  if (!img) {
    unlink(path.c_str()); // not a picture: fetched again next time
    return;
  }
  Fl_Image *&slot = S.thumbs[*key];
  delete slot;
  slot = img;
  g_grid->thumbs_changed();
  if (S.page.id == id) page_thumb_changed();
}

void thumb_worker() {
  for (;;) {
    std::string key;
    {
      std::unique_lock<std::mutex> l(S.mu);
      S.cv.wait(l, [] { return !S.queue.empty(); });
      key = S.queue.back(); // the newest first: what is on screen now
      S.queue.pop_back();
    }
    bool hq = fld::starts_with(key, "hq:");
    std::string id = hq ? key.substr(3) : key;
    if (!yt::valid_id(id)) continue;
    std::string dir = cache_dir() + "/thumbs", path = dir + "/" + id + (hq ? "-hq" : "") + ".jpg";
    struct stat st;
    if (stat(path.c_str(), &st) != 0 || st.st_size == 0) {
      fld::mkdir_p(dir, 0700);
      std::string tmp = path + ".part";
      yt::Run r = yt::run({"curl", "-fsSL", "--max-time", "30", "--max-filesize", "4000000", "-o", tmp, "--",
                           yt::thumb_url(id, hq)});
      if (r.status != 0 || rename(tmp.c_str(), path.c_str()) != 0) {
        unlink(tmp.c_str());
        continue;
      }
    }
    Fl::awake(thumb_ready, new std::string(key));
  }
}

Fl_Image *thumb(const std::string &key) {
  auto it = S.thumbs.find(key);
  if (it != S.thumbs.end()) return it->second;
  if (S.asked.insert(key).second) {
    std::lock_guard<std::mutex> l(S.mu);
    S.queue.push_back(key);
    S.cv.notify_one();
  }
  return nullptr;
}

// Keeps the thumbnail cache under about 2000 files, the oldest going first
void prune_thumbs() {
  std::string dir = cache_dir() + "/thumbs";
  auto names = fld::list_dir(dir);
  if (names.size() < 2000) return;
  std::vector<std::pair<time_t, std::string>> files;
  for (auto &n : names) {
    struct stat st;
    if (stat((dir + "/" + n).c_str(), &st) == 0) files.push_back({st.st_mtime, n});
  }
  std::sort(files.begin(), files.end());
  for (size_t i = 0; i + 1500 < files.size(); i++) unlink((dir + "/" + files[i].second).c_str());
}

// ---- the video page -----------------------------------------------------------------

class VideoPage : public Fl_Group {
public:
  Fl_Box *pic, *title, *meta;
  fld::FlatButton *channel;
  Fl_Button *play, *audio, *dl, *dl_audio, *sub, *copy, *browser;
  Fl_Text_Buffer *buf;
  Fl_Text_Display *desc;
  Fl_Image *shown = nullptr, *scaled = nullptr;

  VideoPage(int X, int Y, int W, int H) : Fl_Group(X, Y, W, H) {
    box(FL_FLAT_BOX);
    color(fld::palette().bg);
    pic = new Fl_Box(X, Y, 10, 10);
    pic->box(FL_FLAT_BOX);
    pic->color(fl_color_average(fld::palette().fg, fld::palette().bg, 0.12f));
    title = new Fl_Box(X, Y, 10, 10);
    title->labelfont(FL_HELVETICA_BOLD);
    title->labelsize(FL_NORMAL_SIZE + 6);
    title->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT | FL_ALIGN_TOP | FL_ALIGN_WRAP);
    channel = new fld::FlatButton(X, Y, 10, 10);
    channel->labelfont(FL_HELVETICA_BOLD);
    channel->labelcolor(fld::palette().accent);
    channel->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT);
    channel->tooltip(_("The channel's videos"));
    meta = new Fl_Box(X, Y, 10, 10);
    meta->labelcolor(fld::palette().fg_dim);
    meta->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT);
    play = new fld::ReturnButton(X, Y, 10, 10, _("Play"));
    audio = new Fl_Button(X, Y, 10, 10, _("Sound only"));
    audio->tooltip(_("Play only the sound (less data)"));
    dl = new Fl_Button(X, Y, 10, 10, _("Download"));
    dl->tooltip(_("Save the video in your Videos folder"));
    dl_audio = new Fl_Button(X, Y, 10, 10, _("Download sound"));
    dl_audio->tooltip(_("Save the sound in your Music folder"));
    sub = new Fl_Button(X, Y, 10, 10, _("Subscribe"));
    copy = new Fl_Button(X, Y, 10, 10, _("Copy link"));
    browser = new Fl_Button(X, Y, 10, 10, _("Open in browser"));
    buf = new Fl_Text_Buffer();
    desc = new Fl_Text_Display(X, Y, 10, 10);
    desc->buffer(buf);
    desc->wrap_mode(Fl_Text_Display::WRAP_AT_BOUNDS, 0);
    desc->box(FL_FLAT_BOX);
    desc->color(fld::palette().bg);
    desc->textcolor(fld::palette().fg);
    desc->textsize(FL_NORMAL_SIZE);
    end();
    resizable(desc);
  }
  ~VideoPage() override {
    pic->image(nullptr);
    delete scaled;
    desc->buffer(nullptr);
    delete buf;
  }

  void show_video(const yt::Video &v) {
    title->copy_label(fld::escape_at(v.title).c_str());
    channel->copy_label(fld::escape_at(v.channel.empty() ? std::string(_("Channel")) : v.channel).c_str());
    std::vector<std::string> bits;
    if (v.live) bits.push_back(_("Live now"));
    if (!yt::format_duration(v.duration).empty()) bits.push_back(yt::format_duration(v.duration));
    if (!yt::format_views(v.views).empty()) bits.push_back(yt::format_views(v.views));
    if (v.published) bits.push_back(fld::format_time(v.published, "%e %B %Y") + " (" +
                                    yt::format_age(time(nullptr), v.published) + ")");
    meta->copy_label(fld::escape_at(fld::join(bits, " \xc2\xb7 ")).c_str());
    buf->text(v.description.empty() ? "" : v.description.c_str());
    update_sub();
    shown = nullptr;
    place();
    redraw();
  }

  void update_sub() {
    bool on = yt::has_sub(S.subs, S.page.channel_id);
    sub->label(on ? _("Unsubscribe") : _("Subscribe"));
    yt::valid_channel_id(S.page.channel_id) ? sub->activate() : sub->deactivate();
    sub->redraw();
  }

  void place() {
    int X = x() + 20, W = w() - 40, Y = y() + 16;
    int pw = std::min(W, 640), ph = pw * 9 / 16;
    pic->resize(X, Y, pw, ph);
    Fl_Image *src = S.thumbs.count("hq:" + S.page.id) ? S.thumbs["hq:" + S.page.id] : nullptr;
    if (!src && S.thumbs.count(S.page.id)) src = S.thumbs[S.page.id];
    if (src != shown || !scaled || scaled->w() != pw) {
      pic->image(nullptr);
      delete scaled;
      scaled = src ? src->copy(pw, ph) : nullptr;
      shown = src;
      pic->image(scaled);
    }
    Y += ph + 12;
    fl_font(title->labelfont(), title->labelsize());
    int tw = W, th = 0;
    fl_measure(title->label() ? title->label() : "", tw, th, 0);
    title->resize(X, Y, W, th + 4);
    Y += th + 8;
    fl_font(FL_HELVETICA_BOLD, FL_NORMAL_SIZE);
    int cw = std::min(W, (int)fl_width(channel->label() ? channel->label() : "") + 16);
    channel->resize(X - 4, Y, cw, 26);
    meta->resize(X + cw + 4, Y, W - cw - 4, 26);
    Y += 34;
    int x = X;
    for (Fl_Button *b : {(Fl_Button *)play, audio, dl, dl_audio, sub, copy, browser}) {
      fl_font(b->labelfont(), b->labelsize());
      int bw = std::max(80, (int)fl_width(b->label()) + 28);
      if (x + bw > X + W && x > X) {
        x = X;
        Y += 38;
      }
      b->resize(x, Y, bw, 32);
      x += bw + 8;
    }
    Y += 44;
    desc->resize(X, Y, W, std::max(40, y() + h() - Y - 10));
  }

  void resize(int X, int Y, int W, int H) override {
    Fl_Widget::resize(X, Y, W, H);
    place();
  }
};

void page_thumb_changed() {
  g_page->place();
  g_page->redraw();
}

// ---- playing and downloading ----------------------------------------------------------

bool have_player() {
  if (!fld::which("fl-media-player").empty()) return true;
  fl_alert("%s", _("The media player (fl-media-player) is not installed."));
  return false;
}

void remember(const yt::Video &v) {
  if (v.is_playlist) return;
  yt::add_history(S.history, v);
  yt::save_history(history_path(), S.history);
}

void play(const yt::Video &v) {
  if (!have_player()) return;
  if (v.is_playlist) {
    go({View::List, yt::channel_videos_url(v.url), 60, {}});
    return;
  }
  remember(v);
  fld::spawn({"fl-media-player", "--", v.url});
  set_status(fld::format(_("Playing “%s” in the media player."), {v.title}));
}

void play_audio(const yt::Video &v) {
  if (!have_player() || !helpers_ready([v] { play_audio(v); })) return;
  remember(v);
  set_status(fld::format(_("Finding the sound of “%s”…"), {v.title}));
  std::vector<std::string> cmd = ytdlp(yt::audio_stream_args(v.url));
  in_thread<yt::Run>([cmd] { return yt::run(cmd); },
                     [v](yt::Run &r) {
                       std::string url;
                       for (auto &l : fld::split(r.out, '\n'))
                         if (yt::is_url(l)) url = fld::trim(l);
                       if (r.status != 0 || url.empty()) {
                         set_status(fld::format(_("The sound could not be found: %s"), {yt::error_line(r.err)}));
                         return;
                       }
                       fld::spawn({"fl-media-player", "--", url});
                       set_status(fld::format(_("Playing the sound of “%s”."), {v.title}));
                     });
}

void play_all() {
  if (!have_player()) return;
  std::vector<yt::Video> vids;
  for (auto &v : g_grid->videos())
    if (!v.is_playlist) vids.push_back(v);
  if (vids.empty()) return;
  std::string dir = getenv("XDG_RUNTIME_DIR") ? getenv("XDG_RUNTIME_DIR") : cache_dir();
  std::string path = dir + "/fl-youtube-" + std::to_string(getpid()) + ".m3u";
  if (!fld::write_file(path, yt::m3u(vids))) return;
  fld::spawn({"fl-media-player", "--", path});
  set_status(fld::format(P_("Playing %d video in the media player.", "Playing %d videos in the media player.",
                            (int)vids.size()),
                         {std::to_string(vids.size())}));
}

void show_downloads(bool busy);
void next_download();

void download(const yt::Video &v, bool audio) {
  if (v.is_playlist) return;
  if (!helpers_ready([v, audio] { download(v, audio); })) return;
  S.downloads.push_back({v, audio});
  if (!S.downloading) next_download();
  else set_status(fld::format(_("“%s” will be downloaded next."), {v.title}));
}

struct DlProgress {
  double pct;
  std::string eta;
};

void next_download() {
  if (S.downloads.empty()) {
    S.downloading = false;
    show_downloads(false);
    return;
  }
  Download d = S.downloads.front();
  S.downloads.pop_front();
  S.downloading = true;
  S.dl_cancel = false;
  std::string dir = d.audio ? folder("MUSIC", "Music") : folder("VIDEOS", "Videos");
  fld::mkdir_p(dir, 0755);
  bool ffmpeg = !fld::which("ffmpeg").empty();
  std::vector<std::string> cmd = ytdlp(yt::download_args(d.video.url, dir, d.audio, ffmpeg));
  g_progress->value(0);
  show_downloads(true);
  set_status(fld::format(_("Downloading “%s”…"), {d.video.title}));
  struct Out {
    yt::Run r;
    std::string file;
  };
  in_thread<Out>(
      [cmd] {
        Out o;
        o.r = yt::run(
            cmd,
            [&o](const std::string &line) {
              double pct;
              std::string eta, path;
              if (yt::parse_progress(line, pct, eta))
                Fl::awake(
                    [](void *p) {
                      std::unique_ptr<DlProgress> d((DlProgress *)p);
                      g_progress->value((float)d->pct);
                      std::string l = std::to_string((int)d->pct) + "%";
                      if (!d->eta.empty()) l += " \xc2\xb7 " + d->eta;
                      g_progress->copy_label(l.c_str());
                    },
                    new DlProgress{pct, eta});
              else if (yt::parse_destination(line, path))
                o.file = path;
            },
            &S.dl_pid);
        return o;
      },
      [d, dir](Out &o) {
        if (S.dl_cancel) {
          set_status(fld::format(_("The download of “%s” was stopped."), {d.video.title}));
          // what was half written goes
          if (!o.file.empty()) {
            unlink((o.file + ".part").c_str());
            unlink(o.file.c_str());
          }
        } else if (o.r.status != 0) {
          set_status(fld::format(_("“%s” could not be downloaded: %s"), {d.video.title, yt::error_line(o.r.err)}));
        } else {
          S.last_saved_dir = dir;
          set_status(fld::format(_("“%s” is saved in %s."), {d.video.title, fld::basename(dir)}));
          g_show->show();
        }
        next_download();
      });
}

void show_downloads(bool busy) {
  if (busy) {
    g_progress->show();
    g_cancel->show();
    g_show->hide();
  } else {
    g_progress->hide();
    g_cancel->hide();
  }
  g_win->redraw();
}

void cancel_download() {
  S.downloads.clear();
  pid_t p = S.dl_pid;
  if (p > 0) {
    S.dl_cancel = true;
    kill(-p, SIGTERM); // its process group: yt-dlp and the ffmpeg it runs
  }
}

// ---- subscriptions ----------------------------------------------------------------

void subscribe(const std::string &id, const std::string &name) {
  if (!yt::valid_channel_id(id)) return;
  bool on = yt::has_sub(S.subs, id);
  if (on) {
    S.subs.erase(std::remove_if(S.subs.begin(), S.subs.end(), [&](const yt::Sub &s) { return s.id == id; }),
                 S.subs.end());
    set_status(fld::format(_("Unsubscribed from %s."), {name}));
  } else {
    S.subs.push_back({id, name.empty() ? id : name});
    set_status(fld::format(_("Subscribed to %s: its new videos are on Home."), {name}));
  }
  fld::mkdir_p(fld::fld_config_dir());
  yt::save_subs(config_path(), S.subs);
  unlink((cache_dir() + "/feeds/" + id + ".xml").c_str());
  refresh_side();
  g_page->update_sub();
  if (!S.stack.empty()) {
    View &v = S.stack.back();
    if (v.kind == View::List) {
      bool now = yt::has_sub(S.subs, S.listing.channel_id);
      g_subscribe->label(now ? _("Unsubscribe") : _("Subscribe"));
      g_subscribe->redraw();
    }
  }
}

// The feeds of the channels followed, from the cache when it is under half an hour old
std::vector<yt::Video> load_feeds(const std::vector<yt::Sub> &subs, bool force) {
  std::vector<yt::Listing> feeds;
  std::string dir = cache_dir() + "/feeds";
  fld::mkdir_p(dir, 0700);
  for (auto &s : subs) {
    std::string path = dir + "/" + s.id + ".xml";
    struct stat st;
    bool fresh = stat(path.c_str(), &st) == 0 && st.st_size > 0 && time(nullptr) - st.st_mtime < 30 * 60;
    if (!fresh || force) {
      std::string tmp = path + ".part";
      yt::Run r = yt::run({"curl", "-fsSL", "--max-time", "20", "--max-filesize", "4000000", "-o", tmp, "--",
                           yt::feed_url(s.id)});
      if (r.status == 0) rename(tmp.c_str(), path.c_str());
      else unlink(tmp.c_str());
    }
    std::string xml;
    yt::Listing l;
    if (fld::read_file(path, xml, 8u << 20) && yt::parse_feed(xml, l)) {
      if (l.title.empty()) l.title = s.name;
      feeds.push_back(l);
    }
  }
  return yt::merge_feeds(feeds);
}

// ---- the views ----------------------------------------------------------------------

void show_grid(const std::string &heading) {
  g_page->hide();
  g_list_group->show();
  g_heading->copy_label(fld::escape_at(heading).c_str());
  g_win->redraw();
}

void grid_buttons(bool play_all, bool subscribe_button, bool subscribed) {
  play_all ? g_play_all->show() : g_play_all->hide();
  subscribe_button ? g_subscribe->show() : g_subscribe->hide();
  g_subscribe->label(subscribed ? _("Unsubscribe") : _("Subscribe"));
  g_list_group->redraw();
}

void select_side(int kind) {
  // 1: Home, 2: History
  if (kind == View::Home) g_side->select(1);
  else if (kind == View::History) g_side->select(2);
  else g_side->deselect();
}

// "Show more": the grid keeps what it shows while the longer list loads
bool g_loading_more = false;

void load_list(const View &v) {
  int gen = ++S.gen;
  bool search = v.kind == View::Search;
  bool more = g_loading_more && !g_grid->videos().empty();
  g_loading_more = false;
  if (!more) {
    show_grid(search ? fld::format(_("Results for “%s”"), {v.target}) : std::string(_("Loading…")));
    grid_buttons(false, false, false);
    g_grid->set({});
    g_grid->message(_("Loading…"));
  } else {
    g_grid->set(g_grid->videos(), false, true); // no "Show more" while it loads
  }
  if (!helpers_ready([] { reload(); })) {
    g_grid->message(_("Getting yt-dlp first…"));
    return;
  }
  std::vector<std::string> cmd =
      ytdlp(search ? yt::search_args(v.target, v.count) : yt::list_args(v.target, v.count));
  set_status(_("Loading…"));
  in_thread<yt::Run>([cmd] { return yt::run(cmd); },
                     [gen, v, search, more](yt::Run &r) {
                       if (gen != S.gen) return;
                       yt::Listing l;
                       std::string err;
                       if (r.status != 0 || !yt::parse_listing(r.out, l, err)) {
                         std::string why = r.status != 0 ? yt::error_line(r.err) : err;
                         std::string msg = fld::format(_("Nothing could be loaded: %s"), {why});
                         if (more) { // what was shown stays, and can be asked for again
                           g_grid->set(g_grid->videos(), true, true);
                           set_status(msg);
                         } else {
                           g_grid->message(msg);
                           set_status("");
                         }
                         return;
                       }
                       // a link to one video opens its page
                       if (!search && l.videos.size() == 1 && r.out.find("\"entries\"") == std::string::npos) {
                         S.stack.pop_back();
                         open_video(l.videos[0]);
                         return;
                       }
                       S.listing = l;
                       if (!search) {
                         g_heading->copy_label(fld::escape_at(l.title.empty() ? v.target : l.title).c_str());
                         if (!S.stack.empty() && S.stack.back().kind == View::List) S.stack.back().video.title = l.title;
                       }
                       bool channel = yt::valid_channel_id(l.channel_id) && !search;
                       grid_buttons(!search && !l.videos.empty(), channel, yt::has_sub(S.subs, l.channel_id));
                       g_grid->set(l.videos, (int)l.videos.size() >= v.count, more);
                       if (l.videos.empty()) g_grid->message(_("Nothing was found."));
                       set_status(fld::format(P_("%d video.", "%d videos.", (int)l.videos.size()),
                                              {std::to_string(l.videos.size())}));
                     });
}

void load_home(bool force) {
  int gen = ++S.gen;
  show_grid(_("New from your subscriptions"));
  grid_buttons(false, false, false);
  g_refresh->show();
  if (S.subs.empty()) {
    g_grid->set({});
    g_grid->message(_("Search for videos above, or paste a link to a video, a channel or a playlist.\n\nThe new "
                      "videos of the channels you subscribe to show here. Subscriptions are kept on this "
                      "computer: no account is needed."));
    return;
  }
  g_grid->set({});
  g_grid->message(_("Loading…"));
  std::vector<yt::Sub> subs = S.subs;
  in_thread<std::vector<yt::Video>>([subs, force] { return load_feeds(subs, force); },
                                    [gen](std::vector<yt::Video> &vids) {
                                      if (gen != S.gen) return;
                                      g_grid->set(vids);
                                      grid_buttons(!vids.empty(), false, false);
                                      if (vids.empty())
                                        g_grid->message(_("The subscriptions' videos could not be loaded."));
                                    });
}

void load_history() {
  ++S.gen;
  show_grid(_("History"));
  grid_buttons(false, false, false);
  g_grid->set(S.history);
  if (S.history.empty()) g_grid->message(_("Videos you play show here."));
}

void show_page(const yt::Video &v) {
  ++S.gen;
  S.page = v;
  g_list_group->hide();
  g_page->show_video(v);
  g_page->show();
  g_page->play->take_focus(); // Enter plays
  thumb("hq:" + v.id);
  // the description and the numbers come from yt-dlp
  if (!helpers_ready([] { reload(); })) return;
  int gen = S.gen;
  std::vector<std::string> cmd = ytdlp(yt::video_args(v.url));
  set_status(_("Loading…"));
  in_thread<yt::Run>([cmd] { return yt::run(cmd); },
                     [gen](yt::Run &r) {
                       if (gen != S.gen) return;
                       set_status("");
                       yt::Listing l;
                       std::string err;
                       if (r.status != 0 || !yt::parse_listing(r.out, l, err) || l.videos.empty()) {
                         if (r.status != 0) set_status(yt::error_line(r.err));
                         return;
                       }
                       yt::Video full = l.videos[0];
                       if (full.channel.empty()) full.channel = S.page.channel;
                       S.page = full;
                       if (!S.stack.empty()) S.stack.back().video = full;
                       g_page->show_video(full);
                     });
}

void go(const View &v, bool push) {
  if (push) S.stack.push_back(v);
  S.stack.size() > 1 ? g_back->activate() : g_back->deactivate();
  g_refresh->hide();
  select_side(v.kind);
  {
    std::lock_guard<std::mutex> l(S.mu);
    S.queue.clear();
    S.asked.clear();
    for (auto &t : S.thumbs) S.asked.insert(t.first);
  }
  switch (v.kind) {
  case View::Home: load_home(false); break;
  case View::History: load_history(); break;
  case View::Search:
  case View::List: load_list(v); break;
  case View::Video: show_page(v.video); break;
  }
  g_win->redraw();
}

void reload() {
  if (!S.stack.empty()) go(S.stack.back(), false);
}

void back() {
  if (S.stack.size() < 2) return;
  S.stack.pop_back();
  go(S.stack.back(), false);
}

void open_video(const yt::Video &v) {
  if (v.is_playlist) {
    go({View::List, yt::channel_videos_url(v.url), 60, v});
    return;
  }
  go({View::Video, v.url, 0, v});
}

void open_channel(const yt::Video &v) {
  std::string url = !v.channel_url.empty() ? v.channel_url
                    : yt::valid_channel_id(v.channel_id) ? "https://www.youtube.com/channel/" + v.channel_id
                                                         : "";
  if (url.empty()) return;
  go({View::List, yt::channel_videos_url(url), 60, {}});
}

void copy_link(const yt::Video &v) {
  Fl::copy(v.url.c_str(), (int)v.url.size(), 1);
  set_status(_("The link is copied."));
}

// What the search field was given: words, a video's link, or a channel or playlist
void submit(const std::string &text) {
  std::string t = fld::trim(text);
  if (t.empty()) return;
  if (yt::is_url(t)) {
    bool video = t.find("watch?v=") != std::string::npos || t.find("youtu.be/") != std::string::npos ||
                 t.find("/shorts/") != std::string::npos || t.find("/live/") != std::string::npos;
    if (video && t.find("list=") == std::string::npos) {
      yt::Video v;
      v.url = t;
      v.title = t;
      // the page shows at once; yt-dlp fills in the rest
      std::string id;
      size_t p = t.find("v=");
      if (p != std::string::npos) id = t.substr(p + 2, 11);
      else if ((p = t.find("youtu.be/")) != std::string::npos) id = t.substr(p + 9, 11);
      else if ((p = t.find("/shorts/")) != std::string::npos) id = t.substr(p + 8, 11);
      if (yt::valid_id(id)) v.id = id;
      go({View::Video, t, 0, v});
    } else {
      go({View::List, yt::channel_videos_url(t), 60, {}});
    }
    return;
  }
  go({View::Search, t, 30, {}});
}

void card_menu(int i) {
  if (i < 0 || i >= (int)g_grid->videos().size()) return;
  yt::Video v = g_grid->videos()[i];
  fld::Menu m;
  if (v.is_playlist) {
    m.item(_("Open"), [v] { open_video(v); });
  } else {
    m.item(_("Play"), [v] { play(v); });
    m.item(_("Play the sound only"), [v] { play_audio(v); });
    m.item(_("Details"), [v] { open_video(v); });
    m.divider();
    m.item(_("Download"), [v] { download(v, false); });
    m.item(_("Download the sound"), [v] { download(v, true); });
    m.divider();
  }
  if (!v.channel.empty() && (!v.channel_url.empty() || yt::valid_channel_id(v.channel_id))) {
    m.item(fld::format(_("Go to %s"), {fld::Menu::text(v.channel)}), [v] { open_channel(v); });
    if (yt::valid_channel_id(v.channel_id))
      m.item(yt::has_sub(S.subs, v.channel_id) ? _("Unsubscribe from the channel") : _("Subscribe to the channel"),
             [v] { subscribe(v.channel_id, v.channel); });
  }
  m.item(_("Copy link"), [v] { copy_link(v); });
  if (!S.stack.empty() && S.stack.back().kind == View::History)
    m.item(_("Remove from history"), [v] {
      S.history.erase(std::remove_if(S.history.begin(), S.history.end(),
                                     [&](const yt::Video &h) { return h.id == v.id; }),
                      S.history.end());
      yt::save_history(history_path(), S.history);
      load_history();
    });
  m.popup();
}

// ---- the sidebar --------------------------------------------------------------------

void refresh_side() {
  g_side->clear();
  g_side->add(_("Home"));
  g_side->add(_("History"));
  g_side->add("@-");
  g_side->add((std::string("@b@s") + _("Subscriptions")).c_str());
  for (auto &s : S.subs) g_side->add(("@." + s.name).c_str());
  if (!S.stack.empty()) select_side(S.stack.back().kind);
}

void side_clicked(Fl_Widget *, void *) {
  int v = g_side->value();
  if (Fl::event_button() == FL_RIGHT_MOUSE && v >= 5) {
    yt::Sub s = S.subs[v - 5];
    fld::Menu m;
    m.item(_("Unsubscribe"), [s] { subscribe(s.id, s.name); });
    m.popup();
    return;
  }
  if (v == 1) go({View::Home, "", 0, {}});
  else if (v == 2) go({View::History, "", 0, {}});
  else if (v >= 5 && v - 5 < (int)S.subs.size())
    go({View::List, "https://www.youtube.com/channel/" + S.subs[v - 5].id + "/videos", 60, {}});
  else if (!S.stack.empty())
    select_side(S.stack.back().kind);
}

// ---- the window ---------------------------------------------------------------------

void build(int W, int H) {
  const fld::Palette &p = fld::palette();
  const int TB = 48, SW = 210, SB = 32;
  g_win = new Fl_Double_Window(W, H, _("YouTube Viewer"));
  g_win->color(p.bg);

  Fl_Group *top = new Fl_Group(0, 0, W, TB);
  g_back = new fld::FlatButton(8, 8, 36, 32);
  g_back->icon_name("go-previous", 20);
  g_back->tooltip(_("Back (Alt+Left)"));
  g_back->callback([](Fl_Widget *, void *) { back(); });
  g_back->deactivate();
  g_search = new fld::SearchInput(SW + 8, 8, W - SW - 16, 32, _("Search, or paste a link to a video, channel or playlist"));
  g_search->when(FL_WHEN_ENTER_KEY_ALWAYS);
  g_search->callback([](Fl_Widget *w, void *) { submit(((Fl_Input *)w)->value()); });
  top->resizable(g_search);
  top->end();

  g_side = new Fl_Hold_Browser(8, TB, SW - 16, H - TB - SB - 8);
  g_side->textsize(FL_NORMAL_SIZE + 1);
  g_side->callback(side_clicked);
  g_side->when(FL_WHEN_RELEASE_ALWAYS);

  int cx = SW, cw = W - SW;
  Fl_Group *center = new Fl_Group(cx, TB, cw, H - TB - SB);
  g_list_group = new Fl_Group(cx, TB, cw, H - TB - SB);
  Fl_Group *head = new Fl_Group(cx, TB, cw, 40);
  g_heading = new Fl_Box(cx + 16, TB, cw - 16 - 3 * 118, 36);
  g_heading->labelfont(FL_HELVETICA_BOLD);
  g_heading->labelsize(FL_NORMAL_SIZE + 5);
  g_heading->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT | FL_ALIGN_CLIP);
  g_refresh = new Fl_Button(cx + cw - 3 * 118, TB + 4, 110, 30, _("Refresh"));
  g_refresh->callback([](Fl_Widget *, void *) { load_home(true); });
  g_subscribe = new Fl_Button(cx + cw - 2 * 118, TB + 4, 110, 30, _("Subscribe"));
  g_subscribe->callback([](Fl_Widget *, void *) {
    std::string name = S.listing.title;
    // a channel's list is called "Name - Videos"
    size_t dash = name.rfind(" - ");
    if (dash != std::string::npos) name = name.substr(0, dash);
    subscribe(S.listing.channel_id, name);
  });
  g_play_all = new Fl_Button(cx + cw - 118, TB + 4, 110, 30, _("Play all"));
  g_play_all->tooltip(_("Play these videos one after another in the media player"));
  g_play_all->callback([](Fl_Widget *, void *) { play_all(); });
  head->resizable(g_heading);
  head->end();
  g_grid = new VideoGrid(cx, TB + 40, cw, H - TB - SB - 40);
  g_grid->thumb_for = [](const yt::Video &v) { return yt::valid_id(v.id) ? thumb(v.id) : nullptr; };
  g_grid->on_open = [](int i) {
    if (i >= 0 && i < (int)g_grid->videos().size()) open_video(g_grid->videos()[i]);
  };
  g_grid->on_menu = card_menu;
  g_grid->on_more = [] {
    if (S.stack.empty()) return;
    View &v = S.stack.back();
    v.count += v.kind == View::Search ? 30 : 60;
    g_loading_more = v.kind == View::Search || v.kind == View::List;
    go(v, false);
  };
  g_list_group->resizable(g_grid);
  g_list_group->end();
  g_page = new VideoPage(cx, TB, cw, H - TB - SB);
  g_page->hide();
  g_page->play->callback([](Fl_Widget *, void *) { play(S.page); });
  g_page->audio->callback([](Fl_Widget *, void *) { play_audio(S.page); });
  g_page->dl->callback([](Fl_Widget *, void *) { download(S.page, false); });
  g_page->dl_audio->callback([](Fl_Widget *, void *) { download(S.page, true); });
  g_page->sub->callback([](Fl_Widget *, void *) { subscribe(S.page.channel_id, S.page.channel); });
  g_page->copy->callback([](Fl_Widget *, void *) { copy_link(S.page); });
  g_page->browser->callback([](Fl_Widget *, void *) { fld::open_path(S.page.url); });
  g_page->channel->callback([](Fl_Widget *, void *) { open_channel(S.page); });
  center->resizable(g_list_group);
  center->end();

  Fl_Group *bar = new Fl_Group(0, H - SB, W, SB);
  g_status = new Fl_Box(12, H - SB, W - 12 - 380, SB);
  g_status->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT | FL_ALIGN_CLIP);
  g_status->labelcolor(p.fg_dim);
  g_status->labelsize(FL_NORMAL_SIZE - 1);
  g_progress = new Fl_Progress(W - 370, H - SB + 6, 200, SB - 12);
  g_progress->minimum(0);
  g_progress->maximum(100);
  g_progress->selection_color(p.accent);
  g_progress->labelsize(FL_NORMAL_SIZE - 2);
  g_progress->hide();
  g_cancel = new Fl_Button(W - 162, H - SB + 3, 74, SB - 6, _("Stop"));
  g_cancel->tooltip(_("Stop downloading"));
  g_cancel->callback([](Fl_Widget *, void *) { cancel_download(); });
  g_cancel->hide();
  g_show = new Fl_Button(W - 84, H - SB + 3, 76, SB - 6, _("Show"));
  g_show->tooltip(_("Open the folder it was saved in"));
  g_show->callback([](Fl_Widget *, void *) {
    if (!S.last_saved_dir.empty()) fld::open_path(S.last_saved_dir);
  });
  g_show->hide();
  bar->resizable(g_status);
  bar->end();

  g_win->end();
  g_win->resizable(center);
  g_win->size_range(720, 460);
  g_win->callback([](Fl_Widget *w, void *) {
    if (Fl::event() == FL_SHORTCUT && Fl::event_key() == FL_Escape) return; // Escape does not close it
    if (S.downloading && fl_choice("%s", _("Keep downloading"), _("Stop and close"), nullptr,
                                   _("A video is still being downloaded.")) != 1)
      return;
    cancel_download();
    w->hide();
  });
  fld::set_window_icon(g_win, "fl-youtube");
}

// Alt+Left back, Ctrl+L or Ctrl+F the search field, F5 again
int keys(int ev) {
  if (ev != FL_SHORTCUT || Fl::modal()) return 0;
  int k = Fl::event_key(), st = Fl::event_state();
  if ((st & FL_ALT) && k == FL_Left) {
    back();
    return 1;
  }
  if (k == FL_BackSpace && Fl::focus() != g_search) {
    back();
    return 1;
  }
  if ((st & FL_CTRL) && (k == 'l' || k == 'f')) {
    g_search->take_focus();
    g_search->insert_position(0, g_search->size());
    return 1;
  }
  if (k == FL_F + 5) {
    if (!S.stack.empty() && S.stack.back().kind == View::Home) load_home(true);
    else reload();
    return 1;
  }
  return 0;
}

} // namespace

int main(int argc, char **argv) {
  std::string start;
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "-h" || a == "--help") {
      printf("Usage: fl-youtube [URL | WORDS...]\n"
             "A YouTube viewer: search, channels, playlists and subscriptions, played in fl-media-player.\n"
             "  URL    a video, channel or playlist to open\n"
             "  WORDS  what to search for\n");
      return 0;
    }
    if (a == "--") continue;
    start += (start.empty() ? "" : " ") + a;
  }
  fld::init_app("fl-youtube", argc, argv);
  Fl::lock();
  S.subs = yt::load_subs(config_path());
  S.history = yt::load_history(history_path());
  build(1120, 740);
  refresh_side();
  Fl::add_handler(keys);
  std::thread(thumb_worker).detach();
  std::thread(prune_thumbs).detach();
  g_win->show();
  // the first run fetches yt-dlp (and later keeps it up to date), as the media player does
  if (webhelpers::update_due() && !webhelpers::updating() && !webhelpers::ytdlp_command().empty())
    webhelpers::update(nullptr);
  if (!start.empty()) {
    S.stack.push_back({View::Home, "", 0, {}});
    g_search->value(start.c_str());
    submit(start);
  } else {
    go({View::Home, "", 0, {}});
  }
  return Fl::run();
}
