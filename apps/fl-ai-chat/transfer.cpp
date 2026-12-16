#include "fld/i18n.h"
#include "transfer.h"

#include <archive.h>
#include <archive_entry.h>

#include <algorithm>
#include <cstring>
#include <ctime>
#include <map>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

#include "codec.h"
#include "fld/json.h"
#include "fld/util.h"
#include "store.h"

namespace aichat {

namespace {

const size_t kMaxFile = 256u << 20, kMaxTotal = 1024u << 20, kMaxEntries = 20000;

bool add_entry(archive *a, const std::string &name, const std::string &data) {
  archive_entry *e = archive_entry_new();
  archive_entry_set_pathname(e, name.c_str());
  archive_entry_set_size(e, (la_int64_t)data.size());
  archive_entry_set_filetype(e, AE_IFREG);
  archive_entry_set_perm(e, 0644);
  archive_entry_set_mtime(e, time(nullptr), 0);
  bool ok = archive_write_header(a, e) == ARCHIVE_OK &&
            (data.empty() || archive_write_data(a, data.data(), data.size()) == (la_ssize_t)data.size());
  archive_entry_free(e);
  return ok;
}

std::string st_date(time_t t) {
  // "June 3, 2025 4:05pm", as SillyTavern writes them
  std::string s = fld::format_time(t, "%B %d, %Y %I:%M%p");
  for (auto &c : s) c = (char)tolower((unsigned char)c);
  if (!s.empty()) s[0] = (char)toupper((unsigned char)s[0]);
  return s;
}

time_t parse_st_date(const fld::Json &v) {
  if (!v.is_string() && !v.is_null()) {
    long long n = v.as_int64();
    return (time_t)(n > 100000000000LL ? n / 1000 : n); // milliseconds or seconds
  }
  std::string s = v.as_string();
  if (s.empty()) return 0;
  const char *fmts[] = {"%B %d, %Y %I:%M%p", "%B %d, %Y %H:%M", "%Y-%m-%dT%H:%M:%S", "%Y-%m-%d@%Hh%Mm%Ss",
                        "%Y-%m-%d %H:%M:%S"};
  for (auto f : fmts) {
    struct tm tm;
    memset(&tm, 0, sizeof tm);
    tm.tm_isdst = -1;
    if (strptime(s.c_str(), f, &tm)) return mktime(&tm);
  }
  return 0;
}

// a file name in a Markdown link
std::string uri_path(const std::string &name) {
  std::string out;
  for (char c : name) {
    if (c == ' ')
      out += "%20";
    else if (c == '(')
      out += "%28";
    else if (c == ')')
      out += "%29";
    else
      out += c;
  }
  return out;
}

} // namespace

std::string safe_file_name(const std::string &name) {
  std::string b = name;
  size_t slash = b.find_last_of("/\\");
  if (slash != std::string::npos) b = b.substr(slash + 1);
  std::string out;
  for (unsigned char c : b)
    if (c >= 0x20 && c != 0x7f && c != ':' && c != '*' && c != '?' && c != '"' && c != '<' && c != '>' && c != '|')
      out += (char)c;
  while (!out.empty() && (out[0] == '.' || out[0] == ' ' || out[0] == '-')) out.erase(0, 1);
  while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
  if (out.size() > 120) out = utf8_cut(out, 120);
  return out;
}

bool export_archive(const Chat &c, const std::string &card_path, const std::string &zip, std::string &err) {
  Chat copy = c;
  std::vector<std::pair<std::string, std::string>> files; // name in the zip, path
  std::set<std::string> used;
  for (auto &m : copy.messages)
    for (auto &a : m.files) {
      std::string base = safe_file_name(fld::basename(a.path));
      if (base.empty()) base = "file";
      std::string name = base;
      for (int n = 2; used.count(name); n++) name = std::to_string(n) + "-" + base;
      used.insert(name);
      files.push_back({"media/" + name, a.path});
      a.path = "media/" + name;
    }
  archive *a = archive_write_new();
  archive_write_set_format_zip(a);
  if (archive_write_open_filename(a, zip.c_str()) != ARCHIVE_OK) {
    err = archive_error_string(a) ? archive_error_string(a) : _("cannot write the file");
    archive_write_free(a);
    return false;
  }
  bool ok = add_entry(a, "chat.json", chat_to_json(copy));
  for (auto &f : files) {
    std::string data;
    if (!fld::read_file(f.second, data, kMaxFile)) continue; // a file that is gone: the chat still says it was there
    ok = ok && add_entry(a, f.first, data);
  }
  if (!card_path.empty()) {
    std::string data;
    if (fld::read_file(card_path, data, 64u << 20))
      ok = ok && add_entry(a, "character/" + safe_file_name(fld::basename(card_path)), data);
  }
  if (!ok) err = archive_error_string(a) ? archive_error_string(a) : _("cannot write the file");
  ok = archive_write_close(a) == ARCHIVE_OK && ok;
  archive_write_free(a);
  if (!ok) unlink(zip.c_str());
  return ok;
}

bool import_archive(const std::string &zip, const std::string &media, Imported &out, std::string &err) {
  out = Imported();
  archive *a = archive_read_new();
  archive_read_support_format_zip(a);
  archive_read_support_filter_all(a);
  if (archive_read_open_filename(a, zip.c_str(), 1 << 16) != ARCHIVE_OK) {
    err = _("this is not a chat archive");
    archive_read_free(a);
    return false;
  }
  std::string json;
  std::map<std::string, std::string> written; // "media/x" → its new path
  size_t total = 0, count = 0;
  bool ok = true;
  archive_entry *e;
  while (ok && archive_read_next_header(a, &e) == ARCHIVE_OK) {
    if (++count > kMaxEntries) {
      err = _("the archive has too many files");
      ok = false;
      break;
    }
    if (archive_entry_filetype(e) != AE_IFREG) continue;
    std::string path = archive_entry_pathname(e) ? archive_entry_pathname(e) : "";
    la_int64_t declared = archive_entry_size_is_set(e) ? archive_entry_size(e) : 0;
    if (declared < 0 || (size_t)declared > kMaxFile) {
      err = _("a file in the archive is too large");
      ok = false;
      break;
    }
    bool wanted = path == "chat.json" || fld::starts_with(path, "media/") || fld::starts_with(path, "character/");
    if (!wanted) continue;
    std::string data;
    char buf[1 << 16];
    la_ssize_t n;
    while ((n = archive_read_data(a, buf, sizeof buf)) > 0) {
      data.append(buf, (size_t)n);
      total += (size_t)n;
      if (data.size() > kMaxFile || total > kMaxTotal) break;
    }
    if (n < 0 || data.size() > kMaxFile || total > kMaxTotal) {
      err = n < 0 ? _("the archive is damaged") : _("the archive is too large");
      ok = false;
      break;
    }
    if (path == "chat.json") {
      json = data;
    } else if (fld::starts_with(path, "media/")) {
      std::string name = safe_file_name(path.substr(6));
      if (name.empty() || written.count(path)) continue;
      fld::mkdir_p(media, 0700);
      std::string dest = fld::unique_name(media, name);
      if (!fld::write_file(dest, data)) {
        err = _("the chat's files could not be written");
        ok = false;
        break;
      }
      chmod(dest.c_str(), 0600);
      written[path] = dest;
    } else if (out.card_bytes.empty()) {
      out.card_bytes = data;
      out.card_file_name = safe_file_name(path.substr(10));
    }
  }
  archive_read_free(a);
  if (ok && (json.empty() || !chat_from_json(json, out.chat))) {
    err = _("this is not a chat archive");
    ok = false;
  }
  if (!ok) {
    for (auto &w : written) unlink(w.second.c_str());
    return false;
  }
  // the files point at their new copies; anything else is left out
  for (auto &m : out.chat.messages) {
    std::vector<Attachment> kept;
    for (auto &f : m.files) {
      auto it = written.find(f.path);
      if (it == written.end()) continue;
      Attachment c = attachment_for(it->second);
      c.name = f.name.empty() ? c.name : f.name;
      if (!f.mime.empty()) {
        c.mime = f.mime;
        c.kind = kind_for_mime(f.mime);
      }
      kept.push_back(c);
    }
    m.files = kept;
  }
  out.card_name.clear();
  return true;
}

std::string export_st_jsonl(const Chat &c, const std::string &user_name, const std::string &char_name) {
  std::string U = user_name.empty() ? "User" : user_name, C = char_name.empty() ? "Assistant" : char_name;
  fld::Json head = fld::Json::object();
  head.set("user_name", U).set("character_name", C);
  head.set("create_date", fld::format_time(c.created ? c.created : time(nullptr), "%Y-%m-%d@%Hh%Mm%Ss"));
  fld::Json meta = fld::Json::object();
  if (!c.note.empty()) meta.set("note_prompt", c.note).set("note_depth", c.note_depth);
  if (!c.memory.empty()) meta.set("memory", c.memory);
  head.set("chat_metadata", meta);
  std::string out = head.dump() + "\n";
  for (auto &m : c.messages) {
    if (m.error) continue;
    bool user = m.role == "user";
    fld::Json j = fld::Json::object();
    j.set("name", !m.name.empty() ? m.name : user ? U : C);
    j.set("is_user", user).set("is_system", m.role == "system");
    j.set("send_date", st_date(m.time ? m.time : time(nullptr)));
    j.set("mes", m.text);
    if (!m.versions.empty()) {
      fld::Json sw = fld::Json::array();
      for (auto &v : m.versions) sw.push(v);
      j.set("swipes", sw).set("swipe_id", m.current);
    }
    fld::Json extra = fld::Json::object();
    if (!m.reasoning.empty()) extra.set("reasoning", m.reasoning);
    j.set("extra", extra);
    out += j.dump() + "\n";
  }
  return out;
}

bool import_st_jsonl(const std::string &text, Imported &out, std::string &err) {
  out = Imported();
  Chat &c = out.chat;
  bool head = false;
  std::string user_name;
  for (auto &line : fld::split(text, '\n')) {
    std::string l = fld::trim(line);
    if (l.empty()) continue;
    fld::Json j;
    if (!fld::Json::parse(l, j) || !j.is_object()) {
      err = _("this is not a SillyTavern chat");
      return false;
    }
    if (!head && (j.has("user_name") || j.has("character_name") || j.has("chat_metadata")) && !j.has("mes")) {
      head = true;
      user_name = j["user_name"].as_string();
      out.card_name = j["character_name"].as_string();
      const fld::Json &meta = j["chat_metadata"];
      c.note = meta["note_prompt"].as_string();
      if (meta.has("note_depth")) c.note_depth = std::max(0, std::min(100, (int)meta["note_depth"].as_int()));
      c.memory = meta["memory"].as_string();
      c.created = parse_st_date(j["create_date"]);
      continue;
    }
    if (!j.has("mes")) continue;
    Message m;
    bool user = j["is_user"].as_bool();
    m.role = user ? "user" : j["is_system"].as_bool() ? "system" : "assistant";
    m.name = j["name"].as_string();
    m.text = j["mes"].as_string();
    m.time = parse_st_date(j["send_date"]);
    for (auto &s : j["swipes"].items())
      if (s.is_string()) m.versions.push_back(s.as_string());
    if (!m.versions.empty()) {
      int id = (int)j["swipe_id"].as_int();
      m.current = std::max(0, std::min((int)m.versions.size() - 1, id));
      m.text = m.versions[m.current];
      if (m.versions.size() == 1) m.versions.clear();
    }
    m.reasoning = j["extra"]["reasoning"].as_string();
    if (!user && out.card_name.empty() && m.role == "assistant") out.card_name = m.name;
    c.messages.push_back(m);
  }
  if (c.messages.empty()) {
    err = _("the chat has no messages");
    return false;
  }
  c.title = out.card_name;
  if (!c.created) c.created = c.messages.front().time;
  return true;
}

std::string export_markdown(const Chat &c, const std::string &user_name, const std::string &char_name,
                            const std::string &files_dir, std::vector<std::pair<std::string, std::string>> &copies) {
  std::string U = user_name.empty() ? "You" : user_name, C = char_name.empty() ? "Assistant" : char_name;
  std::string out = "# " + (c.title.empty() ? std::string("Chat") : c.title) + "\n\n";
  std::set<std::string> used;
  for (auto &m : c.messages) {
    if (m.role == "system") continue;
    std::string who = !m.name.empty() ? m.name : m.role == "user" ? U : C;
    out += "**" + who + "**";
    if (m.time) out += " \xc2\xb7 " + fld::format_time(m.time, "%Y-%m-%d %H:%M");
    out += "\n\n";
    if (!m.text.empty()) out += m.text + "\n\n";
    for (auto &a : m.files) {
      std::string base = safe_file_name(fld::basename(a.path));
      if (base.empty()) base = "file";
      std::string name = base;
      for (int n = 2; used.count(name); n++) name = std::to_string(n) + "-" + base;
      used.insert(name);
      copies.push_back({a.path, name});
      std::string link = files_dir + "/" + uri_path(name);
      out += a.kind == Kind::Image ? "![" + a.name + "](" + link + ")\n\n" : "[" + a.name + "](" + link + ")\n\n";
    }
    out += "---\n\n";
  }
  return out;
}

} // namespace aichat
