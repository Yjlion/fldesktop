#include "fld/i18n.h"
#include "yt_util.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "fld/ini.h"
#include "fld/json.h"
#include "fld/util.h"

namespace yt {

namespace {

bool id_char(char c) { return std::isalnum((unsigned char)c) || c == '-' || c == '_'; }

std::string str(const fld::Json &j, const char *key) {
  const fld::Json &v = j[key];
  return v.is_string() ? v.as_string() : "";
}

double num(const fld::Json &j, const char *key, double def) {
  const fld::Json &v = j[key];
  if (v.is_null() || v.is_string() || v.is_object() || v.is_array()) return def;
  return v.as_number();
}

std::string decode_entities(const std::string &s) {
  if (s.find('&') == std::string::npos) return s;
  std::string out;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] != '&') {
      out += s[i];
      continue;
    }
    size_t semi = s.find(';', i);
    if (semi == std::string::npos || semi - i > 10) {
      out += s[i];
      continue;
    }
    std::string e = s.substr(i + 1, semi - i - 1);
    std::string rep;
    if (e == "amp") rep = "&";
    else if (e == "lt") rep = "<";
    else if (e == "gt") rep = ">";
    else if (e == "quot") rep = "\"";
    else if (e == "apos") rep = "'";
    else if (!e.empty() && e[0] == '#') {
      long cp = e.size() > 1 && (e[1] == 'x' || e[1] == 'X') ? strtol(e.c_str() + 2, nullptr, 16)
                                                             : strtol(e.c_str() + 1, nullptr, 10);
      if (cp > 0 && cp < 0x110000 && !(cp >= 0xd800 && cp < 0xe000)) {
        // UTF-8
        if (cp < 0x80) rep += (char)cp;
        else if (cp < 0x800) {
          rep += (char)(0xc0 | (cp >> 6));
          rep += (char)(0x80 | (cp & 0x3f));
        } else if (cp < 0x10000) {
          rep += (char)(0xe0 | (cp >> 12));
          rep += (char)(0x80 | ((cp >> 6) & 0x3f));
          rep += (char)(0x80 | (cp & 0x3f));
        } else {
          rep += (char)(0xf0 | (cp >> 18));
          rep += (char)(0x80 | ((cp >> 12) & 0x3f));
          rep += (char)(0x80 | ((cp >> 6) & 0x3f));
          rep += (char)(0x80 | (cp & 0x3f));
        }
      }
    }
    if (rep.empty() && e != "#0") {
      out += s[i];
      continue;
    }
    out += rep;
    i = semi;
  }
  return out;
}

// the text of the first <tag>...</tag> in s from `from`, "" if none
std::string tag_text(const std::string &s, const std::string &tag, size_t from = 0, size_t until = std::string::npos) {
  std::string open = "<" + tag + ">", close = "</" + tag + ">";
  size_t a = s.find(open, from);
  if (a == std::string::npos || a >= until) return "";
  a += open.size();
  size_t b = s.find(close, a);
  if (b == std::string::npos || b > until) return "";
  std::string t = s.substr(a, b - a);
  if (fld::starts_with(t, "<![CDATA[") && fld::ends_with(t, "]]>")) return t.substr(9, t.size() - 12);
  return decode_entities(t);
}

// the value of attr in the first <tag .../> from `from`
std::string tag_attr(const std::string &s, const std::string &tag, const std::string &attr, size_t from,
                     size_t until) {
  size_t a = s.find("<" + tag + " ", from);
  if (a == std::string::npos || a >= until) return "";
  size_t end = s.find('>', a);
  if (end == std::string::npos) return "";
  std::string t = s.substr(a, end - a);
  size_t k = t.find(" " + attr + "=\"");
  if (k == std::string::npos) return "";
  k += attr.size() + 3;
  size_t q = t.find('"', k);
  return q == std::string::npos ? "" : decode_entities(t.substr(k, q - k));
}

Video video_from(const fld::Json &e) {
  Video v;
  v.id = str(e, "id");
  v.title = str(e, "title");
  v.channel = str(e, "channel");
  if (v.channel.empty()) v.channel = str(e, "uploader");
  v.channel_id = str(e, "channel_id");
  v.channel_url = str(e, "channel_url");
  if (v.channel_url.empty()) v.channel_url = str(e, "uploader_url");
  v.description = str(e, "description");
  // clamped: yt-dlp's numbers are not to be trusted to fit (1e300, inf)
  double d = num(e, "duration", -1);
  v.duration = d >= 0 ? (int)std::min(1e9, std::round(d)) : -1;
  v.views = e["view_count"].as_int(-1, -1, 1LL << 62);
  long long ts = e["timestamp"].as_int64(0);
  if (ts <= 0) ts = e["release_timestamp"].as_int64(0);
  v.published = ts > 0 ? (time_t)ts : parse_date(str(e, "upload_date"));
  std::string live = str(e, "live_status");
  v.live = live == "is_live";
  v.upcoming = live == "is_upcoming";
  std::string url = str(e, "url");
  if (url.empty()) url = str(e, "webpage_url");
  std::string ie = str(e, "ie_key");
  std::string type = str(e, "_type");
  // a playlist or channel among search results
  if (ie == "YoutubeTab" || type == "playlist" || url.find("/playlist?") != std::string::npos ||
      (!valid_id(v.id) && !url.empty())) {
    v.is_playlist = !valid_id(v.id) || ie == "YoutubeTab" || type == "playlist";
  }
  v.url = v.is_playlist ? url : (valid_id(v.id) ? watch_url(v.id) : url);
  return v;
}

} // namespace

bool valid_id(const std::string &id) {
  if (id.size() != 11) return false;
  for (char c : id)
    if (!id_char(c)) return false;
  return true;
}

bool valid_channel_id(const std::string &id) {
  if (id.size() != 24 || id.compare(0, 2, "UC") != 0) return false;
  for (char c : id)
    if (!id_char(c)) return false;
  return true;
}

std::string watch_url(const std::string &id) { return "https://www.youtube.com/watch?v=" + id; }

std::string thumb_url(const std::string &id, bool large) {
  return "https://i.ytimg.com/vi/" + id + (large ? "/hqdefault.jpg" : "/mqdefault.jpg");
}

std::string feed_url(const std::string &channel_id) {
  return "https://www.youtube.com/feeds/videos.xml?channel_id=" + channel_id;
}

bool parse_listing(const std::string &json, Listing &out, std::string &err) {
  out = Listing();
  fld::Json j;
  if (!fld::Json::parse(json, j) || !j.is_object()) {
    err = _("yt-dlp's answer could not be read");
    return false;
  }
  out.title = str(j, "title");
  out.channel_id = str(j, "channel_id");
  out.channel_url = str(j, "channel_url");
  if (out.channel_url.empty()) out.channel_url = str(j, "uploader_url");
  if (j["entries"].is_array()) {
    for (auto &e : j["entries"].items()) {
      if (!e.is_object()) continue;
      // a channel's page lists its tabs: their videos come in a level down
      if (e["entries"].is_array()) {
        for (auto &f : e["entries"].items())
          if (f.is_object()) {
            Video v = video_from(f);
            if (!v.title.empty() && (valid_id(v.id) || v.is_playlist)) out.videos.push_back(v);
          }
        continue;
      }
      Video v = video_from(e);
      if (v.channel.empty() && !out.channel_id.empty()) {
        v.channel = str(j, "channel");
        if (v.channel.empty()) v.channel = str(j, "uploader");
        v.channel_id = out.channel_id;
        v.channel_url = out.channel_url;
      }
      if (v.title.empty() || v.title == "[Private video]" || v.title == "[Deleted video]") continue;
      if (valid_id(v.id) || v.is_playlist) out.videos.push_back(v);
    }
    return true;
  }
  Video v = video_from(j);
  if (!valid_id(v.id)) {
    err = _("this is not a video, a channel or a playlist");
    return false;
  }
  out.videos.push_back(v);
  if (out.channel_id.empty()) out.channel_id = v.channel_id;
  return true;
}

bool parse_feed(const std::string &xml, Listing &out) {
  out = Listing();
  size_t first = xml.find("<entry>");
  out.title = tag_text(xml, "title", 0, first);
  out.channel_id = tag_text(xml, "yt:channelId", 0, first);
  if (valid_channel_id(out.channel_id)) out.channel_url = "https://www.youtube.com/channel/" + out.channel_id;
  for (size_t at = first; at != std::string::npos;) {
    size_t end = xml.find("</entry>", at);
    if (end == std::string::npos) break;
    Video v;
    v.id = tag_text(xml, "yt:videoId", at, end);
    v.title = tag_text(xml, "title", at, end);
    v.channel_id = tag_text(xml, "yt:channelId", at, end);
    size_t author = xml.find("<author>", at);
    if (author != std::string::npos && author < end) {
      v.channel = tag_text(xml, "name", author, end);
      v.channel_url = tag_text(xml, "uri", author, end);
    }
    v.published = parse_date(tag_text(xml, "published", at, end));
    v.description = tag_text(xml, "media:description", at, end);
    std::string views = tag_attr(xml, "media:statistics", "views", at, end);
    if (!views.empty()) v.views = atoll(views.c_str());
    if (valid_id(v.id)) {
      v.url = watch_url(v.id);
      out.videos.push_back(v);
    }
    at = xml.find("<entry>", end);
  }
  if (out.title.empty() && !out.videos.empty()) out.title = out.videos[0].channel;
  return !out.title.empty() || !out.videos.empty();
}

bool is_url(const std::string &s) {
  std::string t = fld::trim(s);
  return fld::starts_with(t, "https://") || fld::starts_with(t, "http://");
}

bool is_youtube_url(const std::string &s) {
  std::string t = fld::trim(s);
  size_t p = t.find("://");
  if (p == std::string::npos) return false;
  std::string host = t.substr(p + 3);
  host = host.substr(0, host.find_first_of("/?#"));
  host = fld::lower(host);
  return host == "youtube.com" || fld::ends_with(host, ".youtube.com") || host == "youtu.be" ||
         host == "youtube-nocookie.com" || fld::ends_with(host, ".youtube-nocookie.com");
}

std::string channel_videos_url(const std::string &url) {
  if (!is_youtube_url(url)) return url;
  std::string u = url;
  size_t q = u.find_first_of("?#");
  if (q != std::string::npos) u = u.substr(0, q);
  while (fld::ends_with(u, "/")) u.pop_back();
  size_t p = u.find("://");
  std::string path = u.substr(u.find('/', p + 3) == std::string::npos ? u.size() : u.find('/', p + 3));
  auto parts = fld::split(path, '/');
  std::vector<std::string> seg;
  for (auto &x : parts)
    if (!x.empty()) seg.push_back(x);
  // /@name, /channel/UC..., /c/name, /user/name: the channel itself
  bool channel = (seg.size() == 1 && seg[0][0] == '@') ||
                 (seg.size() == 2 && (seg[0] == "channel" || seg[0] == "c" || seg[0] == "user"));
  return channel ? u + "/videos" : url;
}

std::vector<std::string> list_args(const std::string &target, int count) {
  return {"--ignore-config", "-J", "--flat-playlist", "--playlist-end", std::to_string(count), "--", target};
}

std::vector<std::string> search_args(const std::string &words, int count) {
  return list_args("ytsearch" + std::to_string(count) + ":" + fld::trim(words), count);
}

std::vector<std::string> video_args(const std::string &url) {
  return {"--ignore-config", "-J", "--skip-download", "--no-playlist", "--", url};
}

std::vector<std::string> download_args(const std::string &url, const std::string &dir, bool audio,
                                       bool have_ffmpeg) {
  std::vector<std::string> a = {"--ignore-config", "--newline", "--progress-template", kProgressTemplate,
                                "--no-playlist", "-P", dir, "-o", "%(title)s [%(id)s].%(ext)s"};
  if (audio) {
    if (have_ffmpeg) {
      a.insert(a.end(), {"-f", "ba/b", "-x"});
    } else {
      a.insert(a.end(), {"-f", "ba[ext=m4a]/ba"});
    }
  } else {
    a.insert(a.end(), {"-f", have_ffmpeg ? "bv*+ba/b" : "b"});
  }
  a.push_back("--");
  a.push_back(url);
  return a;
}

std::vector<std::string> audio_stream_args(const std::string &url) {
  return {"--ignore-config", "-f", "ba/b", "--get-url", "--no-playlist", "--", url};
}

const char *const kProgressTemplate = "download:FLYT %(progress._percent_str)s ETA %(progress._eta_str)s";

bool parse_progress(const std::string &line, double &percent, std::string &eta) {
  std::string t = fld::trim(line);
  if (!fld::starts_with(t, "FLYT ")) return false;
  std::string rest = fld::trim(t.substr(5));
  size_t pct = rest.find('%');
  if (pct == std::string::npos) return false;
  char *end = nullptr;
  double p = strtod(rest.c_str(), &end);
  if (end == rest.c_str()) return false;
  percent = std::max(0.0, std::min(100.0, p));
  size_t e = rest.find("ETA ");
  eta = e == std::string::npos ? "" : fld::trim(rest.substr(e + 4));
  if (eta == "NA" || eta == "Unknown") eta.clear();
  return true;
}

bool parse_destination(const std::string &line, std::string &path) {
  size_t d = line.find("Destination: ");
  if (d != std::string::npos && line[0] == '[') {
    path = fld::trim(line.substr(d + 13));
    return !path.empty();
  }
  size_t m = line.find("Merging formats into \"");
  if (m != std::string::npos && line[0] == '[') {
    std::string p = line.substr(m + 22);
    if (!p.empty() && p.back() == '"') p.pop_back();
    path = p;
    return !path.empty();
  }
  return false;
}

std::string format_duration(int s) {
  if (s < 0) return "";
  char b[32];
  if (s >= 3600)
    snprintf(b, sizeof b, "%d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
  else
    snprintf(b, sizeof b, "%d:%02d", s / 60, s % 60);
  return b;
}

std::string format_views(long long v) {
  if (v < 0) return "";
  char b[48];
  if (v == 1) return "1 view";
  if (v < 1000)
    snprintf(b, sizeof b, "%lld views", v);
  // the bounds are where rounding moves to the next unit (999,999 is 1M, not 1000K)
  else if (v < 999500)
    snprintf(b, sizeof b, v < 9950 ? "%.1fK views" : "%.0fK views", v / 1000.0);
  else if (v < 999500000)
    snprintf(b, sizeof b, v < 9950000 ? "%.1fM views" : "%.0fM views", v / 1e6);
  else
    snprintf(b, sizeof b, "%.1fB views", v / 1e9);
  std::string s = b;
  // 1.0K → 1K
  size_t z = s.find(".0");
  if (z != std::string::npos && z + 2 < s.size() && !isdigit((unsigned char)s[z + 2])) s.erase(z, 2);
  return s;
}

std::string format_age(time_t now, time_t t) {
  if (t <= 0) return "";
  long long d = (long long)now - (long long)t;
  if (d < 0) return "soon";
  auto unit = [](long long n, const char *one, const char *many) {
    return std::to_string(n) + " " + (n == 1 ? one : many) + " ago";
  };
  if (d < 60) return "just now";
  if (d < 3600) return unit(d / 60, "minute", "minutes");
  if (d < 86400) return unit(d / 3600, "hour", "hours");
  if (d < 7 * 86400) return unit(d / 86400, "day", "days");
  if (d < 31 * 86400) return unit(d / (7 * 86400), "week", "weeks");
  if (d < 365 * 86400) return unit(d / (30 * 86400), "month", "months");
  return unit(d / (365 * 86400), "year", "years");
}

time_t parse_date(const std::string &s) {
  std::string t = fld::trim(s);
  if (t.size() == 8 && t.find_first_not_of("0123456789") == std::string::npos) {
    struct tm tm;
    memset(&tm, 0, sizeof tm);
    tm.tm_year = atoi(t.substr(0, 4).c_str()) - 1900;
    tm.tm_mon = atoi(t.substr(4, 2).c_str()) - 1;
    tm.tm_mday = atoi(t.substr(6, 2).c_str());
    tm.tm_hour = 12;
    return timegm(&tm);
  }
  // 2024-01-31T12:00:00+00:00
  int Y, M, D, h = 0, m = 0, sec = 0;
  if (sscanf(t.c_str(), "%d-%d-%dT%d:%d:%d", &Y, &M, &D, &h, &m, &sec) >= 3) {
    struct tm tm;
    memset(&tm, 0, sizeof tm);
    tm.tm_year = Y - 1900;
    tm.tm_mon = M - 1;
    tm.tm_mday = D;
    tm.tm_hour = h;
    tm.tm_min = m;
    tm.tm_sec = sec;
    time_t r = timegm(&tm);
    // the offset after the time
    size_t tpos = t.find('T');
    if (tpos != std::string::npos) {
      size_t z = t.find_first_of("+-", tpos);
      if (z != std::string::npos && z + 5 < t.size() + 1) {
        int oh = atoi(t.substr(z + 1, 2).c_str()), om = t.size() >= z + 6 ? atoi(t.substr(z + 4, 2).c_str()) : 0;
        int off = (oh * 3600 + om * 60) * (t[z] == '-' ? -1 : 1);
        r -= off;
      }
    }
    return r;
  }
  return 0;
}

std::string m3u(const std::vector<Video> &videos) {
  std::string out = "#EXTM3U\n";
  for (auto &v : videos) {
    if (v.is_playlist || v.url.empty()) continue;
    std::string title = v.title;
    for (auto &c : title)
      if (c == '\n' || c == '\r') c = ' ';
    out += "#EXTINF:" + std::to_string(v.duration) + "," + title + "\n" + v.url + "\n";
  }
  return out;
}

std::vector<Sub> load_subs(const std::string &path) {
  fld::Ini ini;
  ini.load(path);
  std::vector<Sub> out;
  for (auto &k : ini.keys("Subscriptions"))
    if (valid_channel_id(k)) out.push_back({k, ini.get("Subscriptions", k, k)});
  return out;
}

bool save_subs(const std::string &path, const std::vector<Sub> &subs) {
  fld::Ini ini;
  ini.load(path);
  ini.remove_group("Subscriptions");
  for (auto &s : subs)
    if (valid_channel_id(s.id)) {
      std::string name = s.name;
      for (auto &c : name)
        if (c == '\n' || c == '\r') c = ' ';
      ini.set("Subscriptions", s.id, name);
    }
  return ini.save(path);
}

bool has_sub(const std::vector<Sub> &subs, const std::string &id) {
  for (auto &s : subs)
    if (s.id == id) return true;
  return false;
}

std::vector<Video> load_history(const std::string &path) {
  std::string text;
  std::vector<Video> out;
  fld::Json j;
  if (!fld::read_file(path, text, 16u << 20) || !fld::Json::parse(text, j) || !j.is_array()) return out;
  for (auto &e : j.items()) {
    Video v;
    v.id = str(e, "id");
    if (!valid_id(v.id)) continue;
    v.title = str(e, "title");
    v.channel = str(e, "channel");
    v.channel_id = str(e, "channel_id");
    v.channel_url = str(e, "channel_url");
    v.duration = (int)e["duration"].as_int(-1, -1, 1000000000);
    v.views = e["views"].as_int(-1, -1, 1LL << 62);
    v.published = (time_t)e["published"].as_int64(0);
    v.url = watch_url(v.id);
    out.push_back(v);
  }
  return out;
}

bool save_history(const std::string &path, const std::vector<Video> &videos) {
  fld::Json a = fld::Json::array();
  for (auto &v : videos) {
    fld::Json e = fld::Json::object();
    e.set("id", v.id).set("title", v.title).set("channel", v.channel).set("channel_id", v.channel_id);
    e.set("channel_url", v.channel_url).set("duration", v.duration).set("views", (double)v.views);
    e.set("published", (double)v.published);
    a.push(e);
  }
  fld::mkdir_p(fld::dirname(path), 0700);
  return fld::write_file(path, a.dump());
}

void add_history(std::vector<Video> &history, const Video &v, size_t cap) {
  if (!valid_id(v.id)) return;
  for (size_t i = 0; i < history.size(); i++)
    if (history[i].id == v.id) {
      history.erase(history.begin() + i);
      break;
    }
  Video c = v;
  c.description.clear(); // kept small
  history.insert(history.begin(), c);
  if (history.size() > cap) history.resize(cap);
}

std::vector<Video> merge_feeds(const std::vector<Listing> &feeds, size_t cap) {
  std::vector<Video> all;
  for (auto &f : feeds)
    for (auto &v : f.videos) {
      Video c = v;
      if (c.channel.empty()) c.channel = f.title;
      all.push_back(c);
    }
  std::stable_sort(all.begin(), all.end(), [](const Video &a, const Video &b) { return a.published > b.published; });
  if (all.size() > cap) all.resize(cap);
  return all;
}

} // namespace yt
