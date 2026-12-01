// fl-files: the thumbnail cache and thumbnailers (freedesktop.org thumbnail spec)
#include <sys/stat.h>
#include <unistd.h>

#include <cstdlib>
#include <fstream>
#include <string>

#include "test.h"
#include "thumbs.h"

static std::string g_dir;

static void write(const std::string &rel, const std::string &text) {
  std::string path = g_dir + "/" + rel;
  for (size_t i = 1; i < path.size(); i++)
    if (path[i] == '/') mkdir(path.substr(0, i).c_str(), 0755);
  std::ofstream(path) << text;
}

static std::string text_value(const std::string &png, const std::string &key) {
  for (auto &kv : thumbs::png_text(png))
    if (kv.first == key) return kv.second;
  return "<none>";
}

static void test_names() {
  // RFC 1321
  CHECK_EQ(thumbs::md5_hex(""), std::string("d41d8cd98f00b204e9800998ecf8427e"));
  CHECK_EQ(thumbs::md5_hex("abc"), std::string("900150983cd24fb0d6963f7d28e17f72"));
  CHECK_EQ(thumbs::md5_hex("message digest"), std::string("f96b697d7cb7938d525a2f31aaf161d0"));
  CHECK_EQ(thumbs::md5_hex("12345678901234567890123456789012345678901234567890123456789012345678901234567890"),
           std::string("57edf4a22be3c955ac49da2e2107b67a"));
  CHECK_EQ(thumbs::md5_hex(std::string(55, 'a')), std::string("ef1772b6dff9a122358552954ad0df65"));
  CHECK_EQ(thumbs::md5_hex(std::string(56, 'a')), std::string("3b0c8ac703f828b04c6c197006d17218"));
  // the specification's example
  CHECK_EQ(thumbs::md5_hex("file:///home/jens/photos/me.png"), std::string("c6ee772d9e49320e97ec29a7eb5b1697"));

  // as GLib's g_filename_to_uri() writes them
  CHECK_EQ(thumbs::file_uri("/home/jens/photos/me.png"), std::string("file:///home/jens/photos/me.png"));
  CHECK_EQ(thumbs::file_uri("/tmp/a b#\xc3\xbc%.png"), std::string("file:///tmp/a%20b%23%C3%BC%25.png"));
  CHECK_EQ(thumbs::file_uri("/x/(1)+[2]&'@=,;:!$*~.mkv"), std::string("file:///x/(1)+%5B2%5D&'@=,;:!$*~.mkv"));

  CHECK_EQ(thumbs::cache_size_for(64), 128);
  CHECK_EQ(thumbs::cache_size_for(128), 128);
  CHECK_EQ(thumbs::cache_size_for(129), 256);
  CHECK_EQ(thumbs::cache_size_for(512), 512);
  CHECK_EQ(thumbs::cache_size_for(4000), 1024);
  CHECK_EQ(std::string(thumbs::cache_dir_name(256)), std::string("large"));
  CHECK_EQ(thumbs::cache_path("/c/thumbnails", "file:///home/jens/photos/me.png", 128),
           std::string("/c/thumbnails/normal/c6ee772d9e49320e97ec29a7eb5b1697.png"));
  CHECK_EQ(thumbs::cache_path("/c/thumbnails", "file:///a", 1024).find("/c/thumbnails/xx-large/"), (size_t)0);
  CHECK_EQ(thumbs::fail_path("/c/thumbnails", "file:///home/jens/photos/me.png"),
           std::string("/c/thumbnails/fail/fl-files/c6ee772d9e49320e97ec29a7eb5b1697.png"));
  CHECK(thumbs::in_cache_dir("/c/thumbnails", "/c/thumbnails/normal/x.png"));
  CHECK(!thumbs::in_cache_dir("/c/thumbnails", "/c/thumbnails2/x.png"));
  CHECK(!thumbs::in_cache_dir("/c/thumbnails", "/c/thumbnails"));
}

static void test_png() {
  std::string png = g_dir + "/fail/fl-files/x.png";
  CHECK(thumbs::write_fail_mark(png, "file:///v.mkv", 1700000000));
  struct stat st;
  CHECK(stat(png.c_str(), &st) == 0 && (st.st_mode & 0777) == 0600);
  CHECK_EQ(text_value(png, "Thumb::URI"), std::string("file:///v.mkv"));
  CHECK_EQ(text_value(png, "Thumb::MTime"), std::string("1700000000"));
  CHECK(thumbs::cache_valid(png, "file:///v.mkv", 1700000000));
  CHECK(!thumbs::cache_valid(png, "file:///v.mkv", 1700000001)); // the file changed
  CHECK(!thumbs::cache_valid(png, "file:///w.mkv", 1700000000));
  CHECK(!thumbs::cache_valid(g_dir + "/missing.png", "file:///v.mkv", 1700000000));

  // a thumbnailer's picture gets the keys (replacing its own)
  CHECK(thumbs::set_thumb_text(png, "file:///new.webm", 42, 1234));
  CHECK_EQ(text_value(png, "Thumb::URI"), std::string("file:///new.webm"));
  CHECK_EQ(text_value(png, "Thumb::MTime"), std::string("42"));
  CHECK_EQ(text_value(png, "Thumb::Size"), std::string("1234"));
  int uris = 0;
  for (auto &kv : thumbs::png_text(png)) uris += kv.first == "Thumb::URI";
  CHECK_EQ(uris, 1);
  CHECK(thumbs::cache_valid(png, "file:///new.webm", 42));
  // and is still a PNG with its picture: IHDR first, IDAT and IEND kept
  std::ifstream f(png, std::ios::binary);
  std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  CHECK_EQ(data.substr(1, 3), std::string("PNG"));
  CHECK_EQ(data.substr(12, 4), std::string("IHDR"));
  CHECK(data.find("IDAT") != std::string::npos);
  CHECK_EQ(data.substr(data.size() - 8, 4), std::string("IEND"));

  write("not.png", "hello");
  CHECK(!thumbs::set_thumb_text(g_dir + "/not.png", "file:///a", 1));
  CHECK(thumbs::png_text(g_dir + "/not.png").empty());
}

static void test_thumbnailers() {
  thumbs::Thumbnailer t;
  CHECK(thumbs::parse_thumbnailer("# comment\n[Thumbnailer Entry]\nTryExec=ffmpegthumbnailer\n"
                                  "Exec=ffmpegthumbnailer -s %s -i %i -o %o -c png -f\n"
                                  "MimeType=video/mp4;video/x-matroska;\n",
                                  t));
  CHECK_EQ(t.try_exec, std::string("ffmpegthumbnailer"));
  CHECK_EQ(t.mime_types.size(), (size_t)2);
  CHECK_EQ(t.mime_types[1], std::string("video/x-matroska"));
  thumbs::Thumbnailer bad;
  CHECK(!thumbs::parse_thumbnailer("[Desktop Entry]\nExec=x %i\nMimeType=a/b;\n", bad));
  CHECK(!thumbs::parse_thumbnailer("[Thumbnailer Entry]\nExec=x %i %o\n", bad));

  auto a = thumbs::expand_exec("ffmpegthumbnailer -s %s -i %i -o %o -c png -f", "/v/a b.mp4", "file:///v/a%20b.mp4",
                               "/c/out.png", 256);
  CHECK_EQ(a.size(), (size_t)10);
  CHECK_EQ(a[2], std::string("256"));
  CHECK_EQ(a[4], std::string("/v/a b.mp4")); // one argument, no shell
  CHECK_EQ(a[6], std::string("/c/out.png"));
  auto b = thumbs::expand_exec("\"/opt/my thumb\" --uri=%u 100%% %x", "/i", "file:///i", "/o", 128);
  CHECK_EQ(b.size(), (size_t)4);
  CHECK_EQ(b[0], std::string("/opt/my thumb"));
  CHECK_EQ(b[1], std::string("--uri=file:///i"));
  CHECK_EQ(b[2], std::string("100%"));
  CHECK_EQ(b[3], std::string(""));

  // the first data dir wins; a pattern only when no exact match
  write("user/thumbnailers/mine.thumbnailer", "[Thumbnailer Entry]\nExec=true %i %o\nMimeType=video/webm;\n");
  write("sys/thumbnailers/b.thumbnailer", "[Thumbnailer Entry]\nExec=true b %i %o\nMimeType=video/webm;video/*;\n");
  write("sys/thumbnailers/a.thumbnailer", "[Thumbnailer Entry]\nExec=true a %i %o\nMimeType=application/pdf;\n");
  write("sys/thumbnailers/gone.thumbnailer",
        "[Thumbnailer Entry]\nTryExec=no-such-program-here\nExec=no-such-program-here %i %o\nMimeType=image/x-gone;\n");
  write("sys/thumbnailers/readme.txt", "not one");
  auto list = thumbs::load_thumbnailers({g_dir + "/user", g_dir + "/missing", g_dir + "/sys"});
  CHECK_EQ(list.size(), (size_t)3);
  CHECK_EQ(thumbs::load_thumbnailers({g_dir + "/sys"}, true).size(), (size_t)3); // a, b and gone (mine is in user/)
  CHECK_EQ(thumbs::load_thumbnailers({g_dir + "/sys"}).size(), (size_t)2);
  const thumbs::Thumbnailer *w = thumbs::find_thumbnailer(list, "video/webm");
  CHECK(w && w->file.find("/user/") != std::string::npos);
  const thumbs::Thumbnailer *m = thumbs::find_thumbnailer(list, "video/x-matroska");
  CHECK(m && m->file.find("b.thumbnailer") != std::string::npos);
  const thumbs::Thumbnailer *p = thumbs::find_thumbnailer(list, "application/pdf");
  CHECK(p && p->file.find("a.thumbnailer") != std::string::npos);
  CHECK(!thumbs::find_thumbnailer(list, "image/x-gone"));
  // through shared-mime-info's aliases, either way round
  write("user/mime/aliases", "application/x-pdf application/pdf\nvideo/x-matroska video/matroska\n");
  write("sys/mime/aliases", "application/x-pdf application/other\n");
  auto aliases = thumbs::load_mime_aliases({g_dir + "/user", g_dir + "/missing", g_dir + "/sys"});
  CHECK_EQ(aliases.size(), (size_t)2);
  CHECK_EQ(aliases["application/x-pdf"], std::string("application/pdf")); // the first dir wins
  CHECK(!thumbs::find_thumbnailer(list, "application/x-pdf"));
  const thumbs::Thumbnailer *ap = thumbs::find_thumbnailer(list, "application/x-pdf", &aliases);
  CHECK(ap && ap->file.find("a.thumbnailer") != std::string::npos);
  write("old/thumbnailers/old.thumbnailer", "[Thumbnailer Entry]\nExec=true %i %o\nMimeType=video/x-matroska;\n");
  auto old = thumbs::load_thumbnailers({g_dir + "/old"});
  CHECK(!thumbs::find_thumbnailer(old, "video/matroska"));
  CHECK(thumbs::find_thumbnailer(old, "video/matroska", &aliases) != nullptr);
  CHECK(!thumbs::find_thumbnailer(list, "text/plain"));
  CHECK(!thumbs::find_thumbnailer(list, ""));
}

static void test_run() {
  CHECK_EQ(thumbs::run_with_timeout({"true"}, 5), 0);
  CHECK_EQ(thumbs::run_with_timeout({"sh", "-c", "exit 3"}, 5), 3);
  CHECK_EQ(thumbs::run_with_timeout({"no-such-program-here"}, 5), 127);
  // killed at the time limit, with what it started
  time_t t0 = time(nullptr);
  CHECK_EQ(thumbs::run_with_timeout({"sh", "-c", "sleep 30 & sleep 30"}, 1), -2);
  CHECK_EQ(thumbs::run_with_timeout({"sh", "-c", "kill -9 $$"}, 5), -1);
  CHECK(time(nullptr) - t0 < 5);
  CHECK_EQ(thumbs::run_with_timeout({}, 1), -1);
}

int main() {
  char tmpl[] = "/tmp/fl-files-thumbs.XXXXXX";
  g_dir = mkdtemp(tmpl);
  test_names();
  test_png();
  test_thumbnailers();
  test_run();
  std::string cmd = "rm -rf '" + g_dir + "'";
  CHECK_EQ(system(cmd.c_str()), 0);
  return test_result("files-thumbs");
}
