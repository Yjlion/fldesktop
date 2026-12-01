#include "thumbs.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <dirent.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>

namespace thumbs {
namespace {

// ---- MD5 (RFC 1321) ----
struct Md5 {
  uint32_t a = 0x67452301, b = 0xefcdab89, c = 0x98badcfe, d = 0x10325476;
  void block(const unsigned char *p) {
    static const uint32_t K[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
        0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
        0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
        0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
        0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
        0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
        0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
    static const int R[64] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 5, 9,  14, 20, 5, 9,
                              14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                              4, 11, 16, 23, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};
    uint32_t m[16];
    for (int i = 0; i < 16; i++)
      m[i] = (uint32_t)p[i * 4] | (uint32_t)p[i * 4 + 1] << 8 | (uint32_t)p[i * 4 + 2] << 16 |
             (uint32_t)p[i * 4 + 3] << 24;
    uint32_t A = a, B = b, C = c, D = d;
    for (int i = 0; i < 64; i++) {
      uint32_t F;
      int g;
      if (i < 16) { F = (B & C) | (~B & D); g = i; }
      else if (i < 32) { F = (D & B) | (~D & C); g = (5 * i + 1) % 16; }
      else if (i < 48) { F = B ^ C ^ D; g = (3 * i + 5) % 16; }
      else { F = C ^ (B | ~D); g = (7 * i) % 16; }
      uint32_t t = D;
      D = C;
      C = B;
      uint32_t x = A + F + K[i] + m[g];
      B = B + ((x << R[i]) | (x >> (32 - R[i])));
      A = t;
    }
    a += A; b += B; c += C; d += D;
  }
};

// ---- PNG chunks ----
uint32_t crc32(const unsigned char *p, size_t n, uint32_t crc = 0) {
  static uint32_t table[256];
  static bool init = false;
  if (!init) {
    for (uint32_t i = 0; i < 256; i++) {
      uint32_t c = i;
      for (int k = 0; k < 8; k++) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
      table[i] = c;
    }
    init = true;
  }
  crc = ~crc;
  for (size_t i = 0; i < n; i++) crc = table[(crc ^ p[i]) & 0xff] ^ (crc >> 8);
  return ~crc;
}

const char kPngSig[8] = {'\x89', 'P', 'N', 'G', '\r', '\n', '\x1a', '\n'};

uint32_t be32(const std::string &s, size_t i) {
  return (uint32_t)(unsigned char)s[i] << 24 | (uint32_t)(unsigned char)s[i + 1] << 16 |
         (uint32_t)(unsigned char)s[i + 2] << 8 | (uint32_t)(unsigned char)s[i + 3];
}
void put_be32(std::string &s, uint32_t v) {
  s += (char)(v >> 24);
  s += (char)(v >> 16);
  s += (char)(v >> 8);
  s += (char)v;
}

struct Chunk {
  std::string type, data;
};

bool read_whole(const std::string &path, std::string &out, size_t max = 64u << 20) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  std::ostringstream ss;
  ss << f.rdbuf();
  out = ss.str();
  return out.size() <= max;
}

// the chunks of a PNG file; false when it is not one (or is cut short)
bool png_chunks(const std::string &data, std::vector<Chunk> &chunks, bool stop_at_idat = false) {
  if (data.size() < 8 || memcmp(data.data(), kPngSig, 8) != 0) return false;
  size_t i = 8;
  while (i + 12 <= data.size()) {
    uint32_t len = be32(data, i);
    if (len > data.size() - i - 12) return false;
    Chunk c{data.substr(i + 4, 4), data.substr(i + 8, len)};
    i += 12 + len;
    bool end = c.type == "IEND";
    if (stop_at_idat && c.type == "IDAT") return true;
    chunks.push_back(std::move(c));
    if (end) return true;
  }
  return false;
}

void put_chunk(std::string &out, const std::string &type, const std::string &data) {
  put_be32(out, (uint32_t)data.size());
  std::string td = type + data;
  out += td;
  put_be32(out, crc32((const unsigned char *)td.data(), td.size()));
}

bool write_atomic(const std::string &path, const std::string &data) {
  std::string tmp = path + ".tmp" + std::to_string(getpid());
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(data.data(), (std::streamsize)data.size());
    if (!f) { unlink(tmp.c_str()); return false; }
  }
  chmod(tmp.c_str(), 0600); // the spec: private to the user
  if (rename(tmp.c_str(), path.c_str()) != 0) { unlink(tmp.c_str()); return false; }
  return true;
}

void mkdirs(const std::string &dir) {
  for (size_t i = 1; i <= dir.size(); i++)
    if (i == dir.size() || dir[i] == '/') mkdir(dir.substr(0, i).c_str(), 0700);
}

std::string dirname_of(const std::string &p) {
  size_t s = p.rfind('/');
  return s == std::string::npos ? "." : s == 0 ? "/" : p.substr(0, s);
}

std::string trim(const std::string &s) {
  size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
  return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

std::vector<std::string> split_list(const std::string &s) {
  std::vector<std::string> v;
  std::string cur;
  for (char c : s) {
    if (c == ';') {
      if (!trim(cur).empty()) v.push_back(trim(cur));
      cur.clear();
    } else cur += c;
  }
  if (!trim(cur).empty()) v.push_back(trim(cur));
  return v;
}

bool on_path(const std::string &prog) {
  if (prog.empty()) return false;
  if (prog.find('/') != std::string::npos) return access(prog.c_str(), X_OK) == 0;
  const char *p = getenv("PATH");
  std::string path = p ? p : "/usr/local/bin:/usr/bin:/bin";
  std::istringstream in(path);
  std::string d;
  while (std::getline(in, d, ':'))
    if (!d.empty() && access((d + "/" + prog).c_str(), X_OK) == 0) return true;
  return false;
}

} // namespace

std::string md5_hex(const std::string &data) {
  Md5 m;
  size_t n = data.size(), i = 0;
  for (; i + 64 <= n; i += 64) m.block((const unsigned char *)data.data() + i);
  unsigned char tail[128] = {0};
  size_t rest = n - i;
  memcpy(tail, data.data() + i, rest);
  tail[rest] = 0x80;
  size_t tl = rest + 1 + 8 <= 64 ? 64 : 128;
  uint64_t bits = (uint64_t)n * 8;
  for (int k = 0; k < 8; k++) tail[tl - 8 + k] = (unsigned char)(bits >> (8 * k));
  m.block(tail);
  if (tl == 128) m.block(tail + 64);
  char out[33];
  uint32_t w[4] = {m.a, m.b, m.c, m.d};
  for (int k = 0; k < 16; k++) snprintf(out + k * 2, 3, "%02x", (w[k / 4] >> (8 * (k % 4))) & 0xff);
  return out;
}

std::string file_uri(const std::string &path) {
  // the characters GLib's g_filename_to_uri() leaves as they are, so the
  // names match the thumbnails other programs made
  static const char *keep = "-_.~!$&'()*+,;=:@/";
  std::string r = "file://";
  for (unsigned char c : path) {
    if (isalnum(c) || strchr(keep, c)) r += (char)c;
    else {
      char b[4];
      snprintf(b, sizeof b, "%%%02X", c);
      r += b;
    }
  }
  return r;
}

int cache_size_for(int px) {
  for (int s : {128, 256, 512})
    if (px <= s) return s;
  return 1024;
}

const char *cache_dir_name(int size) {
  return size <= 128 ? "normal" : size <= 256 ? "large" : size <= 512 ? "x-large" : "xx-large";
}

std::string cache_path(const std::string &root, const std::string &uri, int size) {
  return root + "/" + cache_dir_name(size) + "/" + md5_hex(uri) + ".png";
}

std::string fail_path(const std::string &root, const std::string &uri) {
  return root + "/fail/fl-files/" + md5_hex(uri) + ".png";
}

bool in_cache_dir(const std::string &root, const std::string &path) {
  return !root.empty() && path.size() > root.size() && path.compare(0, root.size(), root) == 0 &&
         path[root.size()] == '/';
}

std::vector<std::pair<std::string, std::string>> png_text(const std::string &png_path) {
  std::vector<std::pair<std::string, std::string>> v;
  std::string data;
  // the text chunks of a thumbnail come before the image data
  std::ifstream f(png_path, std::ios::binary);
  if (!f) return v;
  char buf[65536];
  f.read(buf, sizeof buf);
  data.assign(buf, (size_t)f.gcount());
  std::vector<Chunk> chunks;
  if (!png_chunks(data, chunks, true)) {
    // text after the first 64 KiB: read it all
    chunks.clear();
    if (!read_whole(png_path, data) || !png_chunks(data, chunks, true)) return v;
  }
  for (auto &c : chunks) {
    if (c.type != "tEXt") continue;
    size_t z = c.data.find('\0');
    if (z == std::string::npos) continue;
    v.push_back({c.data.substr(0, z), c.data.substr(z + 1)});
  }
  return v;
}

bool cache_valid(const std::string &png_path, const std::string &uri, time_t mtime) {
  bool uri_ok = false, mtime_ok = false;
  for (auto &kv : png_text(png_path)) {
    if (kv.first == "Thumb::URI") uri_ok = kv.second == uri;
    else if (kv.first == "Thumb::MTime") mtime_ok = strtoll(kv.second.c_str(), nullptr, 10) == (long long)mtime;
  }
  return uri_ok && mtime_ok;
}

bool set_thumb_text(const std::string &png_path, const std::string &uri, time_t mtime, long long size) {
  std::string data;
  if (!read_whole(png_path, data)) return false;
  std::vector<Chunk> chunks;
  if (!png_chunks(data, chunks) || chunks.empty() || chunks[0].type != "IHDR") return false;
  std::string out(kPngSig, 8);
  put_chunk(out, chunks[0].type, chunks[0].data);
  auto text = [&](const std::string &k, const std::string &v) { put_chunk(out, "tEXt", k + std::string(1, '\0') + v); };
  text("Thumb::URI", uri);
  text("Thumb::MTime", std::to_string((long long)mtime));
  if (size >= 0) text("Thumb::Size", std::to_string(size));
  text("Software", "fl-files");
  for (size_t i = 1; i < chunks.size(); i++) {
    const Chunk &c = chunks[i];
    if ((c.type == "tEXt" || c.type == "iTXt" || c.type == "zTXt") &&
        (c.data.compare(0, 7, "Thumb::") == 0 || c.data.compare(0, 9, "Software\0", 9) == 0))
      continue;
    put_chunk(out, c.type, c.data);
  }
  return write_atomic(png_path, out);
}

bool write_fail_mark(const std::string &png_path, const std::string &uri, time_t mtime) {
  mkdirs(dirname_of(png_path));
  std::string out(kPngSig, 8);
  std::string ihdr;
  put_be32(ihdr, 1);
  put_be32(ihdr, 1);
  ihdr += std::string("\x08\x06\x00\x00\x00", 5); // 8 bits, RGBA
  put_chunk(out, "IHDR", ihdr);
  auto text = [&](const std::string &k, const std::string &v) { put_chunk(out, "tEXt", k + std::string(1, '\0') + v); };
  text("Thumb::URI", uri);
  text("Thumb::MTime", std::to_string((long long)mtime));
  text("Software", "fl-files");
  // zlib, one stored block: filter 0 and a transparent pixel
  const unsigned char raw[5] = {0, 0, 0, 0, 0};
  std::string idat("\x78\x01\x01\x05\x00\xfa\xff", 7);
  idat.append((const char *)raw, 5);
  uint32_t s1 = 1, s2 = 0;
  for (unsigned char c : raw) { s1 = (s1 + c) % 65521; s2 = (s2 + s1) % 65521; }
  put_be32(idat, s2 << 16 | s1);
  put_chunk(out, "IDAT", idat);
  put_chunk(out, "IEND", "");
  return write_atomic(png_path, out);
}

bool parse_thumbnailer(const std::string &text, Thumbnailer &t) {
  std::istringstream in(text);
  std::string line;
  bool section = false;
  while (std::getline(in, line)) {
    line = trim(line);
    if (line.empty() || line[0] == '#') continue;
    if (line[0] == '[') { section = line == "[Thumbnailer Entry]"; continue; }
    if (!section) continue;
    size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
    if (k == "TryExec") t.try_exec = v;
    else if (k == "Exec") t.exec = v;
    else if (k == "MimeType") t.mime_types = split_list(v);
  }
  return !t.exec.empty() && !t.mime_types.empty();
}

std::vector<Thumbnailer> load_thumbnailers(const std::vector<std::string> &data_dirs, bool all) {
  std::vector<Thumbnailer> v;
  for (auto &d : data_dirs) {
    std::string dir = d + "/thumbnailers";
    DIR *dp = opendir(dir.c_str());
    if (!dp) continue;
    std::vector<std::string> names;
    while (dirent *de = readdir(dp)) {
      std::string n = de->d_name;
      if (n.size() > 12 && n.compare(n.size() - 12, 12, ".thumbnailer") == 0) names.push_back(n);
    }
    closedir(dp);
    std::sort(names.begin(), names.end());
    for (auto &n : names) {
      std::string text;
      Thumbnailer t;
      t.file = dir + "/" + n;
      if (!read_whole(t.file, text, 1 << 20) || !parse_thumbnailer(text, t)) continue;
      if (!all) {
        auto argv = expand_exec(t.exec, "", "", "", 0);
        if (argv.empty() || !on_path(argv[0]) || (!t.try_exec.empty() && !on_path(t.try_exec))) continue;
      }
      v.push_back(std::move(t));
    }
  }
  return v;
}

std::map<std::string, std::string> load_mime_aliases(const std::vector<std::string> &data_dirs) {
  std::map<std::string, std::string> m;
  for (auto &d : data_dirs) {
    std::string text;
    if (!read_whole(d + "/mime/aliases", text, 4u << 20)) continue;
    std::istringstream in(text);
    std::string alias, canon;
    while (in >> alias >> canon)
      if (!m.count(alias)) m[alias] = canon; // the first data dir wins
  }
  return m;
}

const Thumbnailer *find_thumbnailer(const std::vector<Thumbnailer> &list, const std::string &mime,
                                    const std::map<std::string, std::string> *aliases) {
  if (mime.empty()) return nullptr;
  auto canon = [&](const std::string &t) -> const std::string & {
    if (aliases) {
      auto it = aliases->find(t);
      if (it != aliases->end()) return it->second;
    }
    return t;
  };
  const std::string &want = canon(mime);
  std::string major = mime.substr(0, mime.find('/'));
  for (auto &t : list)
    for (auto &m : t.mime_types)
      if (m == mime || canon(m) == want) return &t;
  for (auto &t : list)
    for (auto &m : t.mime_types)
      if (m == major + "/*") return &t;
  return nullptr;
}

std::vector<std::string> expand_exec(const std::string &exec, const std::string &input, const std::string &uri,
                                     const std::string &output, int size) {
  std::vector<std::string> args;
  std::string cur;
  bool in_arg = false, quoted = false;
  for (size_t i = 0; i < exec.size(); i++) {
    char c = exec[i];
    if (quoted) {
      if (c == '\\' && i + 1 < exec.size()) cur += exec[++i];
      else if (c == '"') quoted = false;
      else cur += c;
      continue;
    }
    if (c == '"') { quoted = in_arg = true; continue; }
    if (c == ' ' || c == '\t') {
      if (in_arg) args.push_back(cur);
      cur.clear();
      in_arg = false;
      continue;
    }
    in_arg = true;
    cur += c;
  }
  if (in_arg) args.push_back(cur);
  for (auto &a : args) {
    std::string r;
    for (size_t i = 0; i < a.size(); i++) {
      if (a[i] != '%' || i + 1 >= a.size()) { r += a[i]; continue; }
      char f = a[++i];
      if (f == 'i') r += input;
      else if (f == 'u') r += uri;
      else if (f == 'o') r += output;
      else if (f == 's') r += std::to_string(size);
      else if (f == '%') r += '%';
      // other codes: left out
    }
    a = r;
  }
  return args;
}

int run_with_timeout(const std::vector<std::string> &argv, int seconds) {
  if (argv.empty()) return -1;
  std::vector<char *> av;
  for (auto &a : argv) av.push_back(const_cast<char *>(a.c_str()));
  av.push_back(nullptr);
  pid_t pid = fork();
  if (pid < 0) return -1;
  if (pid == 0) {
    setpgid(0, 0); // its helpers are killed with it
    setpriority(PRIO_PROCESS, 0, 10);
    int nul = open("/dev/null", O_RDWR);
    if (nul >= 0) {
      dup2(nul, 0);
      dup2(nul, 1);
      dup2(nul, 2);
    }
    for (int fd = 3; fd < 1024; fd++) close(fd);
    execvp(av[0], av.data());
    _exit(127);
  }
  setpgid(pid, pid);
  struct timespec start;
  clock_gettime(CLOCK_MONOTONIC, &start);
  for (;;) {
    int st = 0;
    pid_t r = waitpid(pid, &st, WNOHANG);
    if (r == pid) return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    if (r < 0) return -1;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (now.tv_sec - start.tv_sec >= seconds) {
      kill(-pid, SIGKILL);
      kill(pid, SIGKILL);
      waitpid(pid, &st, 0);
      return -2;
    }
    struct timespec nap = {0, 20 * 1000 * 1000};
    nanosleep(&nap, nullptr);
  }
}

} // namespace thumbs
