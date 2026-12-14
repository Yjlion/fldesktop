// fl-youtube: the parts with no FLTK and no network, unit tested. What
// yt-dlp prints (-J) becomes lists of videos; a channel's public feed (RSS)
// gives its newest videos; and the commands for yt-dlp are built here.
#pragma once
#include <ctime>
#include <string>
#include <vector>

namespace yt {

struct Video {
  std::string id;      // 11 characters ([A-Za-z0-9_-])
  std::string title;
  std::string channel, channel_id, channel_url;
  std::string description;
  int duration = -1;       // seconds; -1: not known
  long long views = -1;    // -1: not known
  time_t published = 0;    // 0: not known
  bool live = false;       // live now
  bool upcoming = false;   // not yet started
  bool is_playlist = false; // an entry of search results that is a playlist or a channel
  std::string url;         // the page (videos: https://www.youtube.com/watch?v=<id>)
};

struct Listing {
  std::string title;      // the channel, the playlist or the search
  std::string channel_id; // when it is one channel's
  std::string channel_url;
  std::vector<Video> videos;
};

bool valid_id(const std::string &id);
bool valid_channel_id(const std::string &id); // UC + 22 characters
std::string watch_url(const std::string &id);
std::string thumb_url(const std::string &id, bool large = false);
std::string feed_url(const std::string &channel_id);

// yt-dlp -J output: a playlist (search results, a channel, a playlist), or one video
bool parse_listing(const std::string &json, Listing &out, std::string &err);
// A channel's feed (https://www.youtube.com/feeds/videos.xml?channel_id=...)
bool parse_feed(const std::string &xml, Listing &out);

// What was typed: a web address yt-dlp can open, or words to search for
bool is_url(const std::string &s);
bool is_youtube_url(const std::string &s);
// A channel's page leads to its videos (https://www.youtube.com/@name → .../@name/videos)
std::string channel_videos_url(const std::string &url);
// The arguments for a search (ytsearchN:words) or a page, after the base command
std::vector<std::string> list_args(const std::string &target, int count);
std::vector<std::string> search_args(const std::string &words, int count);
std::vector<std::string> video_args(const std::string &url);
// Downloads: the best video and sound (one file without ffmpeg), or only sound
std::vector<std::string> download_args(const std::string &url, const std::string &dir, bool audio, bool have_ffmpeg);
// The stream of the sound only, for playing in the media player
std::vector<std::string> audio_stream_args(const std::string &url);

// A line of yt-dlp's progress ("FLYT 42.3% ETA 00:12"); false for other lines
extern const char *const kProgressTemplate;
bool parse_progress(const std::string &line, double &percent, std::string &eta);
// "Destination: /path" lines say which file is written
bool parse_destination(const std::string &line, std::string &path);

std::string format_duration(int seconds);      // 3:05, 1:02:03; "" when unknown
std::string format_views(long long views);     // 1.2M views
std::string format_age(time_t now, time_t t);  // 3 days ago
// "20240131" or an ISO time → time_t (0 when it cannot be read)
time_t parse_date(const std::string &s);

// A playlist of pages for the media player (M3U with their titles)
std::string m3u(const std::vector<Video> &videos);

// Channels followed here (no account): ~/.config/fldesktop/youtube.ini
struct Sub {
  std::string id, name; // channel id (UC...), its name
};
std::vector<Sub> load_subs(const std::string &ini_path);
bool save_subs(const std::string &ini_path, const std::vector<Sub> &subs);
bool has_sub(const std::vector<Sub> &subs, const std::string &id);

// Videos watched, newest first (JSON), at most `cap`
std::vector<Video> load_history(const std::string &path);
bool save_history(const std::string &path, const std::vector<Video> &videos);
void add_history(std::vector<Video> &history, const Video &v, size_t cap = 300);
// The newest videos of several channels' feeds together, newest first
std::vector<Video> merge_feeds(const std::vector<Listing> &feeds, size_t cap = 150);

} // namespace yt
