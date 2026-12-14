#include "codec.h"

#include <cctype>
#include <cstdio>
#include <ctime>
#include <random>

#include "types.h"
#include "fld/util.h"

namespace aichat {

static const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string base64_encode(const std::string &data) {
  std::string out;
  out.reserve((data.size() + 2) / 3 * 4);
  size_t i = 0;
  const unsigned char *d = (const unsigned char *)data.data();
  for (; i + 2 < data.size(); i += 3) {
    uint32_t v = (d[i] << 16) | (d[i + 1] << 8) | d[i + 2];
    out += kB64[v >> 18];
    out += kB64[(v >> 12) & 63];
    out += kB64[(v >> 6) & 63];
    out += kB64[v & 63];
  }
  if (i < data.size()) {
    uint32_t v = d[i] << 16;
    if (i + 1 < data.size()) v |= d[i + 1] << 8;
    out += kB64[v >> 18];
    out += kB64[(v >> 12) & 63];
    out += i + 1 < data.size() ? kB64[(v >> 6) & 63] : '=';
    out += '=';
  }
  return out;
}

bool base64_decode(const std::string &text, std::string &out) {
  out.clear();
  out.reserve(text.size() * 3 / 4);
  uint32_t acc = 0;
  int bits = 0;
  bool pad = false;
  for (unsigned char c : text) {
    int v;
    if (c >= 'A' && c <= 'Z')
      v = c - 'A';
    else if (c >= 'a' && c <= 'z')
      v = c - 'a' + 26;
    else if (c >= '0' && c <= '9')
      v = c - '0' + 52;
    else if (c == '+' || c == '-')
      v = 62; // '-' and '_': the URL-safe alphabet
    else if (c == '/' || c == '_')
      v = 63;
    else if (c == '=') {
      pad = true;
      continue;
    } else if (isspace(c))
      continue;
    else
      return false;
    if (pad) return false; // data after padding
    acc = (acc << 6) | v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out += (char)((acc >> bits) & 0xff);
    }
  }
  return true;
}

uint32_t crc32(const std::string &data, uint32_t crc) {
  static uint32_t table[256];
  static bool ready = false;
  if (!ready) {
    for (uint32_t n = 0; n < 256; n++) {
      uint32_t c = n;
      for (int k = 0; k < 8; k++) c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
      table[n] = c;
    }
    ready = true;
  }
  crc = ~crc;
  for (unsigned char b : data) crc = table[(crc ^ b) & 0xff] ^ (crc >> 8);
  return ~crc;
}

static const char kPngSig[] = "\x89PNG\r\n\x1a\n";

static uint32_t be32(const std::string &s, size_t at) {
  const unsigned char *p = (const unsigned char *)s.data() + at;
  return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}

static void put_be32(std::string &out, uint32_t v) {
  out += (char)(v >> 24);
  out += (char)(v >> 16);
  out += (char)(v >> 8);
  out += (char)v;
}

bool png_chunks(const std::string &png, std::vector<std::pair<std::string, std::string>> &chunks) {
  chunks.clear();
  if (png.size() < 8 || png.compare(0, 8, std::string(kPngSig, 8)) != 0) return false;
  size_t at = 8;
  while (at + 12 <= png.size()) {
    uint32_t len = be32(png, at);
    if (len > png.size() - at - 12) return false; // runs past the end
    std::string type = png.substr(at + 4, 4);
    chunks.push_back({type, png.substr(at + 8, len)});
    at += 12 + (size_t)len;
    if (type == "IEND") return true;
  }
  return false;
}

std::vector<std::pair<std::string, std::string>> png_text(const std::string &png) {
  std::vector<std::pair<std::string, std::string>> out, chunks;
  if (!png_chunks(png, chunks)) return out;
  for (auto &c : chunks) {
    if (c.first != "tEXt") continue;
    size_t z = c.second.find('\0');
    if (z == std::string::npos) continue;
    out.push_back({c.second.substr(0, z), c.second.substr(z + 1)});
  }
  return out;
}

std::string png_set_text(const std::string &png, const std::vector<std::string> &drop,
                         const std::vector<std::pair<std::string, std::string>> &add) {
  std::vector<std::pair<std::string, std::string>> chunks;
  if (!png_chunks(png, chunks)) return "";
  std::string out(kPngSig, 8);
  auto write = [&](const std::string &type, const std::string &data) {
    put_be32(out, (uint32_t)data.size());
    std::string td = type + data;
    out += td;
    put_be32(out, crc32(td));
  };
  for (auto &c : chunks) {
    if (c.first == "tEXt") {
      size_t z = c.second.find('\0');
      std::string key = z == std::string::npos ? "" : c.second.substr(0, z);
      bool dropped = false;
      for (auto &d : drop) dropped = dropped || d == key;
      if (dropped) continue;
    }
    if (c.first == "IEND")
      for (auto &a : add) write("tEXt", a.first + std::string(1, '\0') + a.second);
    write(c.first, c.second);
  }
  return out;
}

bool png_size(const std::string &png, int &w, int &h) {
  if (png.size() < 24 || png.compare(0, 8, std::string(kPngSig, 8)) != 0 || png.compare(12, 4, "IHDR") != 0)
    return false;
  w = (int)be32(png, 16);
  h = (int)be32(png, 20);
  return w > 0 && h > 0;
}

std::string replace_all(std::string s, const std::string &from, const std::string &to) {
  if (from.empty()) return s;
  size_t at = 0;
  while ((at = s.find(from, at)) != std::string::npos) {
    s.replace(at, from.size(), to);
    at += to.size();
  }
  return s;
}

bool contains_nocase(const std::string &hay, const std::string &needle) {
  if (needle.empty()) return false;
  return fld::lower(hay).find(fld::lower(needle)) != std::string::npos;
}

std::string utf8_cut(const std::string &s, size_t n) {
  if (s.size() <= n) return s;
  while (n > 0 && ((unsigned char)s[n] & 0xc0) == 0x80) n--;
  return s.substr(0, n);
}

std::string slug(const std::string &text) {
  std::string out;
  for (unsigned char c : text) {
    if (isalnum(c))
      out += (char)tolower(c);
    else if (!out.empty() && out.back() != '-')
      out += '-';
    if (out.size() >= 40) break;
  }
  while (!out.empty() && out.back() == '-') out.pop_back();
  return out.empty() ? "chat" : out;
}

std::string new_id() {
  static std::mt19937 rng(std::random_device{}());
  char b[64];
  time_t t = time(nullptr);
  struct tm tm;
  localtime_r(&t, &tm);
  strftime(b, sizeof b, "%Y%m%d-%H%M%S", &tm);
  char r[16];
  snprintf(r, sizeof r, "-%04x", (unsigned)(rng() & 0xffff));
  return std::string(b) + r;
}

// ---- types.h helpers --------------------------------------------------------

void Message::set_text(const std::string &t) {
  text = t;
  if (!versions.empty()) versions[current] = t;
}

void Message::add_version(const std::string &t) {
  if (versions.empty()) versions.push_back(text);
  versions.push_back(t);
  current = (int)versions.size() - 1;
  text = t;
}

void Message::show_version(int i) {
  if (versions.empty() || i < 0 || i >= (int)versions.size()) return;
  current = i;
  text = versions[i];
}

const char *mode_id(Mode m) {
  switch (m) {
  case Mode::Image: return "image";
  case Mode::Audio: return "audio";
  case Mode::Speech: return "speech";
  default: return "chat";
  }
}

Mode mode_from_id(const std::string &s) {
  if (s == "image") return Mode::Image;
  if (s == "audio") return Mode::Audio;
  if (s == "speech") return Mode::Speech;
  return Mode::Chat;
}

std::string mime_for(const std::string &path) {
  static const struct {
    const char *ext, *mime;
  } table[] = {
      {"png", "image/png"},
      {"jpg", "image/jpeg"},
      {"jpeg", "image/jpeg"},
      {"webp", "image/webp"},
      {"gif", "image/gif"},
      {"bmp", "image/bmp"},
      {"mp3", "audio/mpeg"},
      {"wav", "audio/wav"},
      {"ogg", "audio/ogg"},
      {"oga", "audio/ogg"},
      {"opus", "audio/opus"},
      {"flac", "audio/flac"},
      {"m4a", "audio/mp4"},
      {"aac", "audio/aac"},
      {"webm", "audio/webm"},
      {"pdf", "application/pdf"},
      {"txt", "text/plain"},
      {"md", "text/markdown"},
      {"markdown", "text/markdown"},
      {"csv", "text/csv"},
      {"json", "application/json"},
      {"html", "text/html"},
      {"htm", "text/html"},
      {"xml", "text/xml"},
      {"odt", "application/vnd.oasis.opendocument.text"},
      {"docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document"},
      {"rtf", "text/rtf"},
  };
  std::string e = fld::extension(path);
  for (auto &t : table)
    if (e == t.ext) return t.mime;
  // source code and other text read as text
  static const char *text_ext[] = {"c",  "h",   "cpp", "hpp", "cc",   "py",   "js",  "ts",  "rs",  "go",  "java", "sh",
                                   "rb", "php", "css", "ini", "toml", "yaml", "yml", "log", "tex", "sql", "lua"};
  for (auto t : text_ext)
    if (e == t) return "text/plain";
  return "application/octet-stream";
}

Kind kind_for_mime(const std::string &mime) {
  if (fld::starts_with(mime, "image/")) return Kind::Image;
  if (fld::starts_with(mime, "audio/")) return Kind::Audio;
  if (fld::starts_with(mime, "text/") || mime == "application/json" || mime == "application/pdf" ||
      fld::starts_with(mime, "application/vnd.oasis") || fld::starts_with(mime, "application/vnd.openxml"))
    return Kind::Document;
  return Kind::Other;
}

Attachment attachment_for(const std::string &path) {
  Attachment a;
  a.path = path;
  a.name = fld::basename(path);
  a.mime = mime_for(path);
  a.kind = kind_for_mime(a.mime);
  return a;
}

std::string extension_for_mime(const std::string &mime) {
  static const struct {
    const char *mime, *ext;
  } table[] = {
      {"image/png", "png"},  {"image/jpeg", "jpg"}, {"image/webp", "webp"}, {"image/gif", "gif"},
      {"audio/mpeg", "mp3"}, {"audio/mp3", "mp3"},  {"audio/wav", "wav"},   {"audio/x-wav", "wav"},
      {"audio/wave", "wav"}, {"audio/ogg", "ogg"},  {"audio/opus", "opus"}, {"audio/flac", "flac"},
      {"audio/aac", "aac"},  {"audio/mp4", "m4a"},  {"video/mp4", "mp4"},   {"video/webm", "webm"},
  };
  std::string m = fld::lower(mime.substr(0, mime.find(';')));
  for (auto &t : table)
    if (m == t.mime) return t.ext;
  return "bin";
}

} // namespace aichat
