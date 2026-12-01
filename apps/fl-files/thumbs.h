// fl-files: thumbnails as the freedesktop.org thumbnail specification has
// them - the shared cache in ~/.cache/thumbnails, and the thumbnailers other
// packages install (share/thumbnailers/*.thumbnailer). No FLTK (unit tested).
#pragma once
#include <ctime>
#include <map>
#include <string>
#include <vector>

namespace thumbs {

// MD5 of `data`, 32 lowercase hex digits (the cache's file names)
std::string md5_hex(const std::string &data);

// file:///a%20b.png for /a b.png
std::string file_uri(const std::string &path);

// The cache size for a picture shown at `px` (pixels, scaled for the screen):
// 128 (normal), 256 (large), 512 (x-large) or 1024 (xx-large)
int cache_size_for(int px);
// "normal", "large", "x-large", "xx-large"
const char *cache_dir_name(int size);
// <root>/<size dir>/<md5 of uri>.png (root: ~/.cache/thumbnails)
std::string cache_path(const std::string &root, const std::string &uri, int size);
// <root>/fail/fl-files/<md5 of uri>.png: a file that could not be thumbnailed
std::string fail_path(const std::string &root, const std::string &uri);
// whether a file is in the thumbnail cache (never thumbnailed)
bool in_cache_dir(const std::string &root, const std::string &path);

// The uncompressed text chunks (tEXt) of a PNG file: key=value pairs.
std::vector<std::pair<std::string, std::string>> png_text(const std::string &png_path);
// Whether a cached thumbnail (or failure mark) belongs to this version of the
// file: Thumb::URI and Thumb::MTime match.
bool cache_valid(const std::string &png_path, const std::string &uri, time_t mtime);
// Puts Thumb::URI, Thumb::MTime (and Thumb::Size when size >= 0) into a PNG
// file, replacing any it had. False when the file is not a PNG.
bool set_thumb_text(const std::string &png_path, const std::string &uri, time_t mtime, long long size = -1);
// Writes a 1x1 transparent PNG with the Thumb keys (a failure mark).
bool write_fail_mark(const std::string &png_path, const std::string &uri, time_t mtime);

// ---- thumbnailers ----
struct Thumbnailer {
  std::string file;    // the .thumbnailer it came from
  std::string try_exec;
  std::string exec;    // "ffmpegthumbnailer -i %i -o %o -s %s"
  std::vector<std::string> mime_types;
};
// one .thumbnailer file ([Thumbnailer Entry]); false without Exec or MimeType
bool parse_thumbnailer(const std::string &text, Thumbnailer &t);
// All of them in <dir>/thumbnailers for each data dir, in order (the first
// one for a type wins; a user's ~/.local/share comes first). Those whose
// TryExec (or program) is not installed are left out unless `all`.
std::vector<Thumbnailer> load_thumbnailers(const std::vector<std::string> &data_dirs, bool all = false);
// shared-mime-info's aliases (<dir>/mime/aliases): old name -> current name
// ("video/x-matroska" -> "video/matroska"); thumbnailers often list old ones
std::map<std::string, std::string> load_mime_aliases(const std::vector<std::string> &data_dirs);
// the thumbnailer for a type (exact or through an alias, else a "video/*"
// pattern), or null
const Thumbnailer *find_thumbnailer(const std::vector<Thumbnailer> &list, const std::string &mime,
                                    const std::map<std::string, std::string> *aliases = nullptr);
// Exec split into arguments (with "..." quoting) and %i %u %o %s %% filled in
std::vector<std::string> expand_exec(const std::string &exec, const std::string &input, const std::string &uri,
                                     const std::string &output, int size);

// Runs argv (no shell; output to /dev/null, low priority) and kills it after
// `seconds`. The exit status; -2 when it took too long, -1 when it could not
// start or a signal ended it.
int run_with_timeout(const std::vector<std::string> &argv, int seconds);

} // namespace thumbs
