// fl-youtube helpers: yt-dlp's JSON, channel feeds, commands, progress,
// formatting, subscriptions and history
#include <algorithm>
#include <cstdlib>
#include <string>
#include <unistd.h>

#include "fld/util.h"
#include "proc.h"
#include "test.h"
#include "yt_util.h"

using namespace yt;

static void test_ids() {
  CHECK(valid_id("dQw4w9WgXcQ"));
  CHECK(valid_id("a-b_c-d_e-f"));
  CHECK(!valid_id("short"));
  CHECK(!valid_id("dQw4w9WgXcQx"));
  CHECK(!valid_id("dQw4w9Wg/cQ"));
  CHECK(!valid_id("dQw4w9Wg cQ"));
  CHECK(valid_channel_id("UCabcdefghijklmnopqrstuv"));
  CHECK(!valid_channel_id("UCabcdefghijklmnopqrstu"));
  CHECK(!valid_channel_id("XXabcdefghijklmnopqrstuv"));
  CHECK(!valid_channel_id("UCabcdefghijklmnopqrst/v"));
  CHECK_EQ(watch_url("dQw4w9WgXcQ"), std::string("https://www.youtube.com/watch?v=dQw4w9WgXcQ"));
  CHECK_EQ(thumb_url("dQw4w9WgXcQ"), std::string("https://i.ytimg.com/vi/dQw4w9WgXcQ/mqdefault.jpg"));
  CHECK_EQ(thumb_url("dQw4w9WgXcQ", true), std::string("https://i.ytimg.com/vi/dQw4w9WgXcQ/hqdefault.jpg"));
  CHECK_EQ(feed_url("UCabcdefghijklmnopqrstuv"),
           std::string("https://www.youtube.com/feeds/videos.xml?channel_id=UCabcdefghijklmnopqrstuv"));
}

static void test_listing() {
  // search results: videos, a playlist, a channel, deleted and broken entries
  const std::string search = R"({"_type":"playlist","id":"cats","title":"cats","entries":[
    {"_type":"url","ie_key":"Youtube","id":"aaaaaaaaaaa","url":"https://www.youtube.com/watch?v=aaaaaaaaaaa",
     "title":"Cat one","channel":"Cats & Co","channel_id":"UCabcdefghijklmnopqrstuv",
     "channel_url":"https://www.youtube.com/channel/UCabcdefghijklmnopqrstuv","duration":125.0,"view_count":1234,
     "timestamp":1700000000},
    {"_type":"url","ie_key":"Youtube","id":"bbbbbbbbbbb","title":"Cat live","uploader":"Up","live_status":"is_live",
     "duration":null,"view_count":null,"upload_date":"20240131"},
    {"_type":"url","ie_key":"YoutubeTab","id":"PLxyz","url":"https://www.youtube.com/playlist?list=PLxyz","title":"A list"},
    {"_type":"url","id":"ccccccccccc","title":"[Deleted video]"},
    {"_type":"url","id":"bad id","title":"no"},
    {"_type":"url","id":"ddddddddddd","title":""},
    "junk", 42
  ]})";
  Listing l;
  std::string err;
  CHECK(parse_listing(search, l, err));
  CHECK_EQ(l.title, std::string("cats"));
  CHECK_EQ(l.videos.size(), (size_t)3);
  if (l.videos.size() == 3) {
    const Video &a = l.videos[0];
    CHECK_EQ(a.id, std::string("aaaaaaaaaaa"));
    CHECK_EQ(a.title, std::string("Cat one"));
    CHECK_EQ(a.channel, std::string("Cats & Co"));
    CHECK_EQ(a.channel_id, std::string("UCabcdefghijklmnopqrstuv"));
    CHECK_EQ(a.duration, 125);
    CHECK_EQ(a.views, 1234LL);
    CHECK_EQ((long long)a.published, 1700000000LL);
    CHECK(!a.live && !a.is_playlist);
    CHECK_EQ(a.url, watch_url("aaaaaaaaaaa"));
    const Video &b = l.videos[1];
    CHECK_EQ(b.channel, std::string("Up"));
    CHECK(b.live);
    CHECK_EQ(b.duration, -1);
    CHECK_EQ(b.views, -1LL);
    CHECK_EQ((long long)b.published, (long long)parse_date("20240131"));
    CHECK_EQ(b.url, watch_url("bbbbbbbbbbb"));
    const Video &c = l.videos[2];
    CHECK(c.is_playlist);
    CHECK_EQ(c.url, std::string("https://www.youtube.com/playlist?list=PLxyz"));
  }

  // a channel's page: its videos come one level down, under its tabs
  const std::string channel = R"({"_type":"playlist","title":"Some channel","channel":"Some channel",
    "channel_id":"UCabcdefghijklmnopqrstuv","channel_url":"https://www.youtube.com/channel/UCabcdefghijklmnopqrstuv",
    "entries":[{"_type":"playlist","title":"Videos","entries":[
      {"id":"eeeeeeeeeee","title":"E"},{"id":"fffffffffff","title":"F"}]}]})";
  CHECK(parse_listing(channel, l, err));
  CHECK_EQ(l.channel_id, std::string("UCabcdefghijklmnopqrstuv"));
  CHECK_EQ(l.videos.size(), (size_t)2);

  // a channel's videos tab: entries without the channel get the listing's
  const std::string tab = R"({"title":"Some channel - Videos","channel":"Some channel",
    "channel_id":"UCabcdefghijklmnopqrstuv","channel_url":"https://www.youtube.com/channel/UCabcdefghijklmnopqrstuv",
    "entries":[{"id":"eeeeeeeeeee","title":"E","duration":61}]})";
  CHECK(parse_listing(tab, l, err));
  CHECK_EQ(l.videos.size(), (size_t)1);
  if (!l.videos.empty()) {
    CHECK_EQ(l.videos[0].channel, std::string("Some channel"));
    CHECK_EQ(l.videos[0].channel_id, std::string("UCabcdefghijklmnopqrstuv"));
  }

  // one video
  const std::string one = R"({"id":"ggggggggggg","title":"G","description":"line 1\nline 2","channel":"Ch",
    "channel_id":"UCabcdefghijklmnopqrstuv","duration":3725,"view_count":5,"webpage_url":"https://www.youtube.com/watch?v=ggggggggggg"})";
  CHECK(parse_listing(one, l, err));
  CHECK_EQ(l.videos.size(), (size_t)1);
  if (!l.videos.empty()) {
    CHECK_EQ(l.videos[0].description, std::string("line 1\nline 2"));
    CHECK_EQ(l.videos[0].duration, 3725);
  }
  CHECK_EQ(l.channel_id, std::string("UCabcdefghijklmnopqrstuv"));

  // numbers that do not fit (found by the fuzzer in the AI chat): clamped, not undefined
  CHECK(parse_listing(R"({"id":"hhhhhhhhhhh","title":"H","duration":1e300,"view_count":-1e300,"timestamp":1e300})", l, err));
  if (!l.videos.empty()) {
    CHECK_EQ(l.videos[0].duration, 1000000000);
    CHECK_EQ(l.videos[0].views, -1LL);
    CHECK(l.videos[0].published > 0);
  }

  // not something to show
  CHECK(!parse_listing("not json", l, err));
  CHECK(!err.empty());
  CHECK(!parse_listing("[1,2]", l, err));
  CHECK(!parse_listing(R"({"id":"x","title":"not a video"})", l, err));
  CHECK(l.videos.empty());
  CHECK(parse_listing(R"({"title":"nothing","entries":[]})", l, err));
  CHECK(l.videos.empty());
}

static void test_feed() {
  const std::string xml = R"(<?xml version="1.0" encoding="UTF-8"?>
<feed xmlns:yt="http://www.youtube.com/xml/schemas/2015" xmlns:media="http://search.yahoo.com/mrss/" xmlns="http://www.w3.org/2005/Atom">
 <link rel="self" href="http://www.youtube.com/feeds/videos.xml?channel_id=UCabcdefghijklmnopqrstuv"/>
 <id>yt:channel:abcdefghijklmnopqrstuv</id>
 <yt:channelId>UCabcdefghijklmnopqrstuv</yt:channelId>
 <title>Tom &amp; Jerry&#39;s &#x263A; channel</title>
 <author><name>Tom &amp; Jerry</name><uri>https://www.youtube.com/channel/UCabcdefghijklmnopqrstuv</uri></author>
 <published>2015-01-01T00:00:00+00:00</published>
 <entry>
  <id>yt:video:hhhhhhhhhhh</id>
  <yt:videoId>hhhhhhhhhhh</yt:videoId>
  <yt:channelId>UCabcdefghijklmnopqrstuv</yt:channelId>
  <title>First &lt;one&gt;</title>
  <link rel="alternate" href="https://www.youtube.com/watch?v=hhhhhhhhhhh"/>
  <author><name>Tom &amp; Jerry</name><uri>https://www.youtube.com/channel/UCabcdefghijklmnopqrstuv</uri></author>
  <published>2024-01-31T12:00:00+01:00</published>
  <updated>2024-02-01T00:00:00+00:00</updated>
  <media:group>
   <media:title>First &lt;one&gt;</media:title>
   <media:description>About it</media:description>
   <media:community><media:starRating count="10" average="5.00" min="1" max="5"/><media:statistics views="4321"/></media:community>
  </media:group>
 </entry>
 <entry>
  <yt:videoId>not valid</yt:videoId>
  <title>skipped</title>
 </entry>
 <entry>
  <yt:videoId>iiiiiiiiiii</yt:videoId>
  <title><![CDATA[Second & last]]></title>
  <published>2024-02-01T00:00:00+00:00</published>
 </entry>
</feed>)";
  Listing l;
  CHECK(parse_feed(xml, l));
  CHECK_EQ(l.title, std::string("Tom & Jerry's \xe2\x98\xba channel"));
  CHECK_EQ(l.channel_id, std::string("UCabcdefghijklmnopqrstuv"));
  CHECK_EQ(l.channel_url, std::string("https://www.youtube.com/channel/UCabcdefghijklmnopqrstuv"));
  CHECK_EQ(l.videos.size(), (size_t)2);
  if (l.videos.size() == 2) {
    const Video &a = l.videos[0];
    CHECK_EQ(a.id, std::string("hhhhhhhhhhh"));
    CHECK_EQ(a.title, std::string("First <one>"));
    CHECK_EQ(a.channel, std::string("Tom & Jerry"));
    CHECK_EQ(a.views, 4321LL);
    CHECK_EQ(a.description, std::string("About it"));
    CHECK_EQ((long long)a.published, (long long)parse_date("2024-01-31T11:00:00+00:00"));
    CHECK_EQ(a.url, watch_url("hhhhhhhhhhh"));
    CHECK_EQ(l.videos[1].title, std::string("Second & last"));
    CHECK_EQ(l.videos[1].views, -1LL);
  }
  CHECK(!parse_feed("", l));
  CHECK(!parse_feed("<html>not found</html>", l));
  CHECK(!parse_feed("<entry><yt:videoId>hhhhhhhhhhh</yt:videoId>", l)); // cut short
}

static void test_urls_and_args() {
  CHECK(is_url("https://www.youtube.com/watch?v=x"));
  CHECK(is_url("  http://example.org "));
  CHECK(!is_url("cute cats"));
  CHECK(!is_url("file:///etc/passwd"));
  CHECK(is_youtube_url("https://www.youtube.com/watch?v=x"));
  CHECK(is_youtube_url("https://m.youtube.com/@name"));
  CHECK(is_youtube_url("https://YouTu.be/abc"));
  CHECK(is_youtube_url("https://www.youtube-nocookie.com/embed/x"));
  CHECK(!is_youtube_url("https://youtube.com.evil.example/watch"));
  CHECK(!is_youtube_url("https://notyoutube.com/x"));
  CHECK(!is_youtube_url("youtube.com"));

  CHECK_EQ(channel_videos_url("https://www.youtube.com/@name"), std::string("https://www.youtube.com/@name/videos"));
  CHECK_EQ(channel_videos_url("https://www.youtube.com/@name/"), std::string("https://www.youtube.com/@name/videos"));
  CHECK_EQ(channel_videos_url("https://www.youtube.com/channel/UCabcdefghijklmnopqrstuv?si=1"),
           std::string("https://www.youtube.com/channel/UCabcdefghijklmnopqrstuv/videos"));
  CHECK_EQ(channel_videos_url("https://www.youtube.com/c/name"), std::string("https://www.youtube.com/c/name/videos"));
  CHECK_EQ(channel_videos_url("https://www.youtube.com/@name/shorts"), std::string("https://www.youtube.com/@name/shorts"));
  CHECK_EQ(channel_videos_url("https://www.youtube.com/watch?v=x"), std::string("https://www.youtube.com/watch?v=x"));
  CHECK_EQ(channel_videos_url("https://www.youtube.com/playlist?list=PL1"),
           std::string("https://www.youtube.com/playlist?list=PL1"));
  CHECK_EQ(channel_videos_url("https://example.org/@x"), std::string("https://example.org/@x"));
  CHECK_EQ(channel_videos_url("https://www.youtube.com"), std::string("https://www.youtube.com"));

  // what was typed comes after "--", so "-o x" is words, not an option
  auto s = search_args("  -o /etc/x ", 30);
  CHECK_EQ(s.back(), std::string("ytsearch30:-o /etc/x"));
  CHECK_EQ(s[s.size() - 2], std::string("--"));
  CHECK(std::find(s.begin(), s.end(), "--flat-playlist") != s.end());
  CHECK(std::find(s.begin(), s.end(), "--ignore-config") != s.end());
  auto li = list_args("https://www.youtube.com/@x/videos", 60);
  CHECK_EQ(li.back(), std::string("https://www.youtube.com/@x/videos"));
  CHECK(std::find(li.begin(), li.end(), "60") != li.end());
  auto v = video_args("--exec=rm");
  CHECK_EQ(v[v.size() - 2], std::string("--"));
  CHECK_EQ(v.back(), std::string("--exec=rm"));
  auto au = audio_stream_args("https://youtu.be/x");
  CHECK(std::find(au.begin(), au.end(), "--get-url") != au.end());
  CHECK_EQ(au[au.size() - 2], std::string("--"));

  auto d = download_args("https://youtu.be/x", "/home/u/Videos", false, true);
  CHECK_EQ(d.back(), std::string("https://youtu.be/x"));
  CHECK_EQ(d[d.size() - 2], std::string("--"));
  auto has = [](const std::vector<std::string> &a, const std::string &x, const std::string &next = "") {
    for (size_t i = 0; i < a.size(); i++)
      if (a[i] == x && (next.empty() || (i + 1 < a.size() && a[i + 1] == next))) return true;
    return false;
  };
  CHECK(has(d, "-P", "/home/u/Videos"));
  CHECK(has(d, "-f", "bv*+ba/b"));
  CHECK(has(d, "--progress-template", kProgressTemplate));
  CHECK(!has(d, "-x"));
  CHECK(has(download_args("u", "/d", false, false), "-f", "b"));
  auto a1 = download_args("u", "/d", true, true);
  CHECK(has(a1, "-x"));
  CHECK(has(a1, "-f", "ba/b"));
  auto a2 = download_args("u", "/d", true, false);
  CHECK(!has(a2, "-x"));
  CHECK(has(a2, "-f", "ba[ext=m4a]/ba"));
}

static void test_progress() {
  double p = -1;
  std::string eta = "x";
  CHECK(parse_progress("FLYT  42.3% ETA 00:12", p, eta));
  CHECK_NEAR(p, 42.3);
  CHECK_EQ(eta, std::string("00:12"));
  CHECK(parse_progress("FLYT 100.0% ETA NA", p, eta));
  CHECK_NEAR(p, 100);
  CHECK(eta.empty());
  CHECK(parse_progress("FLYT 150% ETA Unknown", p, eta));
  CHECK_NEAR(p, 100);
  CHECK(eta.empty());
  CHECK(!parse_progress("[download]  42.3% of 10MiB", p, eta));
  CHECK(!parse_progress("FLYT NA ETA NA", p, eta));
  CHECK(!parse_progress("FLYT", p, eta));
  CHECK(!parse_progress("", p, eta));

  std::string path;
  CHECK(parse_destination("[download] Destination: /home/u/Videos/A [x].webm", path));
  CHECK_EQ(path, std::string("/home/u/Videos/A [x].webm"));
  CHECK(parse_destination("[ExtractAudio] Destination: /home/u/Music/A [x].opus", path));
  CHECK_EQ(path, std::string("/home/u/Music/A [x].opus"));
  CHECK(parse_destination("[Merger] Merging formats into \"/home/u/Videos/A [x].mkv\"", path));
  CHECK_EQ(path, std::string("/home/u/Videos/A [x].mkv"));
  CHECK(!parse_destination("title: Destination: /etc/x", path));
  CHECK(!parse_destination("[download] Destination: ", path));
  CHECK(!parse_destination("", path));
}

static void test_format() {
  CHECK_EQ(format_duration(-1), std::string(""));
  CHECK_EQ(format_duration(0), std::string("0:00"));
  CHECK_EQ(format_duration(185), std::string("3:05"));
  CHECK_EQ(format_duration(3723), std::string("1:02:03"));
  CHECK_EQ(format_views(-1), std::string(""));
  CHECK_EQ(format_views(0), std::string("0 views"));
  CHECK_EQ(format_views(1), std::string("1 view"));
  CHECK_EQ(format_views(999), std::string("999 views"));
  CHECK_EQ(format_views(1000), std::string("1K views"));
  CHECK_EQ(format_views(1234), std::string("1.2K views"));
  CHECK_EQ(format_views(56789), std::string("57K views"));
  CHECK_EQ(format_views(999999), std::string("1M views"));
  CHECK_EQ(format_views(1500000), std::string("1.5M views"));
  CHECK_EQ(format_views(25000000), std::string("25M views"));
  CHECK_EQ(format_views(2100000000LL), std::string("2.1B views"));

  time_t now = 1700000000;
  CHECK_EQ(format_age(now, 0), std::string(""));
  CHECK_EQ(format_age(now, now + 100), std::string("soon"));
  CHECK_EQ(format_age(now, now - 10), std::string("just now"));
  CHECK_EQ(format_age(now, now - 60), std::string("1 minute ago"));
  CHECK_EQ(format_age(now, now - 7200), std::string("2 hours ago"));
  CHECK_EQ(format_age(now, now - 86400 * 3), std::string("3 days ago"));
  CHECK_EQ(format_age(now, now - 86400 * 14), std::string("2 weeks ago"));
  CHECK_EQ(format_age(now, now - 86400 * 65), std::string("2 months ago"));
  CHECK_EQ(format_age(now, now - 86400 * 400), std::string("1 year ago"));

  CHECK_EQ((long long)parse_date("20240131"), 1706702400LL); // noon UTC
  CHECK_EQ((long long)parse_date("2024-01-31T12:00:00+00:00"), 1706702400LL);
  CHECK_EQ((long long)parse_date("2024-01-31T13:30:00+01:30"), 1706702400LL);
  CHECK_EQ((long long)parse_date("2024-01-31T07:00:00-05:00"), 1706702400LL);
  CHECK_EQ((long long)parse_date("2024-01-31T12:00:00Z"), 1706702400LL);
  CHECK_EQ((long long)parse_date(""), 0LL);
  CHECK_EQ((long long)parse_date("yesterday"), 0LL);
  CHECK_EQ((long long)parse_date("2024013"), 0LL);

  std::vector<Video> vs(3);
  vs[0].title = "One\nline";
  vs[0].url = watch_url("aaaaaaaaaaa");
  vs[0].duration = 61;
  vs[1].title = "A list";
  vs[1].url = "https://www.youtube.com/playlist?list=PL";
  vs[1].is_playlist = true;
  vs[2].title = "Two";
  vs[2].url = watch_url("bbbbbbbbbbb");
  CHECK_EQ(m3u(vs), std::string("#EXTM3U\n#EXTINF:61,One line\nhttps://www.youtube.com/watch?v=aaaaaaaaaaa\n"
                                "#EXTINF:-1,Two\nhttps://www.youtube.com/watch?v=bbbbbbbbbbb\n"));
}

static void test_library(const std::string &dir) {
  std::string ini = dir + "/youtube.ini";
  fld::write_file(ini, "[Window]\nWidth=800\n");
  std::vector<Sub> subs = {{"UCabcdefghijklmnopqrstuv", "First\nname"},
                           {"not a channel", "dropped"},
                           {"UCbbbbbbbbbbbbbbbbbbbbbb", "Second"}};
  CHECK(save_subs(ini, subs));
  auto back = load_subs(ini);
  CHECK_EQ(back.size(), (size_t)2);
  if (back.size() == 2) {
    CHECK_EQ(back[0].id, std::string("UCabcdefghijklmnopqrstuv"));
    CHECK_EQ(back[0].name, std::string("First name"));
    CHECK_EQ(back[1].name, std::string("Second"));
  }
  CHECK(has_sub(back, "UCbbbbbbbbbbbbbbbbbbbbbb"));
  CHECK(!has_sub(back, "UCcccccccccccccccccccccc"));
  std::string text;
  fld::read_file(ini, text);
  CHECK(text.find("Width=800") != std::string::npos); // other settings stay
  CHECK(load_subs(dir + "/missing.ini").empty());

  std::vector<Video> h;
  Video a;
  a.id = "aaaaaaaaaaa";
  a.title = "A";
  a.description = "long";
  a.duration = 10;
  a.views = 5;
  a.published = 1700000000;
  Video b = a;
  b.id = "bbbbbbbbbbb";
  b.title = "B";
  Video bad = a;
  bad.id = "../x";
  add_history(h, a);
  add_history(h, b);
  add_history(h, bad);
  add_history(h, a); // to the top again, not twice
  CHECK_EQ(h.size(), (size_t)2);
  CHECK_EQ(h[0].id, std::string("aaaaaaaaaaa"));
  CHECK(h[0].description.empty());
  for (int i = 0; i < 5; i++) add_history(h, b, 1);
  CHECK_EQ(h.size(), (size_t)1);
  add_history(h, a);
  std::string hist = dir + "/data/history.json";
  CHECK(save_history(hist, h));
  auto hb = load_history(hist);
  CHECK_EQ(hb.size(), (size_t)2);
  if (hb.size() == 2) {
    CHECK_EQ(hb[0].id, std::string("aaaaaaaaaaa"));
    CHECK_EQ(hb[0].duration, 10);
    CHECK_EQ(hb[0].views, 5LL);
    CHECK_EQ((long long)hb[0].published, 1700000000LL);
    CHECK_EQ(hb[0].url, watch_url("aaaaaaaaaaa"));
  }
  fld::write_file(hist, R"([{"id":"../../etc","title":"x"},{"id":"ccccccccccc","title":"C"},5])");
  hb = load_history(hist);
  CHECK_EQ(hb.size(), (size_t)1);
  fld::write_file(hist, "garbage");
  CHECK(load_history(hist).empty());

  Listing f1, f2;
  f1.title = "One";
  f2.title = "Two";
  Video x;
  x.id = "xxxxxxxxxxx";
  x.published = 300;
  Video y = x;
  y.id = "yyyyyyyyyyy";
  y.published = 100;
  y.channel = "Named";
  Video z = x;
  z.id = "zzzzzzzzzzz";
  z.published = 200;
  f1.videos = {x, y};
  f2.videos = {z};
  auto m = merge_feeds({f1, f2});
  CHECK_EQ(m.size(), (size_t)3);
  if (m.size() == 3) {
    CHECK_EQ(m[0].id, std::string("xxxxxxxxxxx"));
    CHECK_EQ(m[0].channel, std::string("One"));
    CHECK_EQ(m[1].id, std::string("zzzzzzzzzzz"));
    CHECK_EQ(m[1].channel, std::string("Two"));
    CHECK_EQ(m[2].channel, std::string("Named"));
  }
  CHECK_EQ(merge_feeds({f1, f2}, 2).size(), (size_t)2);
}

static void test_proc() {
  std::vector<std::string> lines;
  Run r = run({"/bin/sh", "-c", "echo one; echo two; echo 'WARNING: w' >&2; echo 'ERROR: it broke' >&2; exit 3"},
              [&](const std::string &l) { lines.push_back(l); });
  CHECK_EQ(r.status, 3);
  CHECK_EQ(r.out, std::string("one\ntwo\n"));
  CHECK_EQ(lines.size(), (size_t)2);
  CHECK_EQ(error_line(r.err), std::string("it broke"));
  CHECK_EQ(error_line("WARNING: only\nsomething else\n"), std::string("something else"));
  CHECK_EQ(error_line(""), std::string(""));
  Run missing = run({"/nonexistent/yt-dlp"});
  CHECK(missing.status != 0);
  Run big = run({"/bin/sh", "-c", "head -c 100000 /dev/zero"}, nullptr, nullptr, 1000);
  CHECK(big.out.empty());
  CHECK_EQ(big.status, -1);
  CHECK_EQ(error_line(big.err), std::string("the answer was too long"));
}

int main() {
  char tmpl[] = "/tmp/test_youtube.XXXXXX";
  if (!mkdtemp(tmpl)) return 1;
  std::string dir = tmpl;
  test_ids();
  test_listing();
  test_feed();
  test_urls_and_args();
  test_progress();
  test_format();
  test_library(dir);
  test_proc();
  std::string cmd = "rm -rf '" + dir + "'";
  if (system(cmd.c_str()) != 0) fprintf(stderr, "could not remove %s\n", dir.c_str());
  return test_result("youtube");
}
