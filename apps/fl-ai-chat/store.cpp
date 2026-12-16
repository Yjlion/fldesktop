#include "fld/i18n.h"
#include "store.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

#include "codec.h"
#include "fld/ini.h"
#include "fld/json.h"
#include "fld/util.h"

namespace aichat {

std::string app_dir() {
  std::string d = fld::data_home() + "/fldesktop/ai-chat";
  fld::mkdir_p(d, 0700);
  return d;
}

static std::string sub(const char *name) {
  std::string d = app_dir() + "/" + name;
  fld::mkdir_p(d, 0700);
  return d;
}

std::string chats_dir() { return sub("chats"); }
std::string characters_dir() { return sub("characters"); }
std::string media_dir(const std::string &chat_id) { return app_dir() + "/media/" + chat_id; }
std::string settings_path() { return fld::fld_config_dir() + "/ai-chat.ini"; }

// ---- chats ------------------------------------------------------------------

static fld::Json params_json(const Params &p) {
  fld::Json j = fld::Json::object();
  j.set("max_tokens", p.max_tokens).set("context", p.context);
  j.set("temperature", p.temperature).set("top_p", p.top_p).set("min_p", p.min_p).set("rep_pen", p.rep_pen);
  j.set("top_k", p.top_k).set("effort", p.effort);
  j.set("width", p.width).set("height", p.height).set("steps", p.steps).set("count", p.count);
  j.set("cfg", p.cfg).set("seed", (double)p.seed).set("sampler", p.sampler).set("negative", p.negative);
  j.set("denoise", p.denoise).set("seconds", p.seconds).set("voice", p.voice);
  return j;
}

static Params params_from(const fld::Json &j) {
  Params p;
  auto num = [&](const char *k, double def) { return j[k].type() == fld::Json::Number ? j[k].as_number() : def; };
  auto inum = [&](const char *k, int def) { return (int)j[k].as_int(def); };
  p.max_tokens = inum("max_tokens", p.max_tokens);
  p.context = inum("context", p.context);
  p.temperature = num("temperature", p.temperature);
  p.top_p = num("top_p", p.top_p);
  p.min_p = num("min_p", p.min_p);
  p.rep_pen = num("rep_pen", p.rep_pen);
  p.top_k = inum("top_k", p.top_k);
  p.effort = j["effort"].as_string();
  p.width = inum("width", p.width);
  p.height = inum("height", p.height);
  p.steps = inum("steps", p.steps);
  p.count = inum("count", p.count);
  p.cfg = num("cfg", p.cfg);
  p.seed = j["seed"].as_int64(p.seed);
  p.sampler = j["sampler"].as_string();
  p.negative = j["negative"].as_string();
  p.denoise = num("denoise", p.denoise);
  p.seconds = num("seconds", p.seconds);
  p.voice = j["voice"].as_string();
  return p;
}

std::string chat_to_json(const Chat &c) {
  fld::Json j = fld::Json::object();
  j.set("format", 1).set("id", c.id).set("title", c.title);
  j.set("backend", c.backend).set("model", c.model).set("media_model", c.media_model).set("mode", mode_id(c.mode));
  j.set("character", c.character).set("system", c.system);
  if (!c.memory.empty()) j.set("memory", c.memory);
  if (!c.note.empty()) j.set("note", c.note).set("note_depth", c.note_depth);
  if (c.trim_sentences) j.set("trim_sentences", true);
  j.set("created", (double)c.created).set("updated", (double)c.updated);
  j.set("params", params_json(c.params));
  fld::Json msgs = fld::Json::array();
  for (auto &m : c.messages) {
    fld::Json mj = fld::Json::object();
    mj.set("role", m.role).set("text", m.text).set("time", (double)m.time);
    if (!m.name.empty()) mj.set("name", m.name);
    if (!m.versions.empty()) {
      fld::Json v = fld::Json::array();
      for (auto &s : m.versions) v.push(s);
      mj.set("versions", v).set("current", m.current);
    }
    if (!m.reasoning.empty()) mj.set("reasoning", m.reasoning);
    if (!m.files.empty()) {
      fld::Json f = fld::Json::array();
      for (auto &a : m.files) f.push(fld::Json::object().set("path", a.path).set("name", a.name).set("mime", a.mime));
      mj.set("files", f);
    }
    if (!m.blocks.empty())
      mj.set("blocks", m.blocks).set("blocks_model", m.blocks_model).set("blocks_version", m.blocks_version);
    if (m.error) mj.set("error", true);
    msgs.push(mj);
  }
  j.set("messages", msgs);
  return j.dump();
}

bool chat_from_json(const std::string &json, Chat &c) {
  fld::Json j;
  if (!fld::Json::parse(json, j) || !j.is_object() || !j["messages"].is_array()) return false;
  c = Chat();
  c.id = j["id"].as_string();
  c.title = j["title"].as_string();
  c.backend = j["backend"].as_string();
  c.model = j["model"].as_string();
  c.media_model = j["media_model"].as_string();
  c.mode = mode_from_id(j["mode"].as_string());
  c.character = j["character"].as_string();
  c.system = j["system"].as_string();
  c.memory = j["memory"].as_string();
  c.note = j["note"].as_string();
  if (j.has("note_depth")) c.note_depth = std::max(0, std::min(100, (int)j["note_depth"].as_int()));
  c.trim_sentences = j["trim_sentences"].as_bool();
  c.created = (time_t)j["created"].as_int64();
  c.updated = (time_t)j["updated"].as_int64();
  c.params = params_from(j["params"]);
  for (auto &mj : j["messages"].items()) {
    Message m;
    m.role = mj["role"].as_string();
    m.name = mj["name"].as_string();
    m.text = mj["text"].as_string();
    m.time = (time_t)mj["time"].as_int64();
    for (auto &v : mj["versions"].items()) m.versions.push_back(v.as_string());
    m.current = (int)mj["current"].as_int();
    if (m.current < 0 || m.current >= (int)m.versions.size())
      m.current = m.versions.empty() ? 0 : (int)m.versions.size() - 1;
    if (!m.versions.empty()) m.text = m.versions[m.current];
    m.reasoning = mj["reasoning"].as_string();
    for (auto &f : mj["files"].items()) {
      Attachment a = attachment_for(f["path"].as_string());
      if (f["name"].is_string()) a.name = f["name"].as_string();
      if (f["mime"].is_string() && !f["mime"].as_string().empty()) {
        a.mime = f["mime"].as_string();
        a.kind = kind_for_mime(a.mime);
      }
      m.files.push_back(a);
    }
    m.blocks = mj["blocks"].as_string();
    m.blocks_model = mj["blocks_model"].as_string();
    m.blocks_version = mj.has("blocks_version") ? (int)mj["blocks_version"].as_int() : -1;
    m.error = mj["error"].as_bool();
    if (m.role == "user" || m.role == "assistant" || m.role == "system") c.messages.push_back(m);
  }
  return true;
}

std::string title_for(const Chat &c) {
  for (auto &m : c.messages)
    if (m.role == "user" && !fld::trim(m.text).empty()) {
      std::string t = fld::trim(m.text);
      for (auto &ch : t)
        if (ch == '\n' || ch == '\t') ch = ' ';
      return t.size() > 48 ? utf8_cut(t, 45) + "…" : t;
    }
  return "";
}

bool save_chat(Chat &c, const std::string &dir) {
  fld::mkdir_p(dir, 0700);
  if (c.id.empty()) c.id = new_id();
  if (c.created == 0) c.created = time(nullptr);
  c.updated = time(nullptr);
  if (c.title.empty()) c.title = title_for(c);
  // written whole and then renamed: a crash leaves the old file
  std::string path = dir + "/" + c.id + ".json", tmp = path + ".tmp";
  if (!fld::write_file(tmp, chat_to_json(c))) return false;
  chmod(tmp.c_str(), 0600);
  return rename(tmp.c_str(), path.c_str()) == 0;
}

bool load_chat(const std::string &dir, const std::string &id, Chat &c) {
  std::string text;
  if (!fld::read_file(dir + "/" + id + ".json", text) || !chat_from_json(text, c)) return false;
  c.id = id;
  return true;
}

std::vector<ChatInfo> list_chats(const std::string &dir) {
  std::vector<ChatInfo> out;
  for (auto &f : fld::list_dir(dir)) {
    if (!fld::ends_with(f, ".json")) continue;
    Chat c;
    std::string id = f.substr(0, f.size() - 5);
    if (!load_chat(dir, id, c)) continue;
    out.push_back({id, c.title, c.character, c.updated});
  }
  std::sort(out.begin(), out.end(), [](const ChatInfo &a, const ChatInfo &b) {
    return a.updated != b.updated ? a.updated > b.updated : a.id > b.id;
  });
  return out;
}

// ---- settings ---------------------------------------------------------------

static const char kBackendPrefix[] = "backend:";

Settings load_settings(const std::string &path) {
  Settings s;
  fld::Ini ini;
  bool have = ini.load(path);
  s.persona.name = ini.get("Persona", "Name", "");
  s.persona.description = ini.get("Persona", "Description", "");
  s.persona.description = replace_all(s.persona.description, "\\n", "\n");
  s.persona.picture = ini.get("Persona", "Picture", "");
  s.last_backend = ini.get("General", "Backend", "");
  s.theme = ini.get("General", "Theme", "");
  for (auto &g : ini.groups()) {
    if (!fld::starts_with(g, kBackendPrefix)) continue;
    std::string name = g.substr(strlen(kBackendPrefix));
    const Preset *p = find_preset(ini.get(g, "Preset", "custom"));
    BackendConfig c = config_from_preset(p ? *p : *find_preset("custom"), name);
    c.key.clear();
    c.type = type_from_id(ini.get(g, "Type", type_id(c.type)));
    c.url = ini.get(g, "URL", c.url);
    c.model = ini.get(g, "Model", c.model);
    c.image_model = ini.get(g, "ImageModel", c.image_model);
    c.speech_model = ini.get(g, "SpeechModel", c.speech_model);
    c.transcribe_model = ini.get(g, "TranscribeModel", c.transcribe_model);
    c.voice = ini.get(g, "Voice", c.voice);
    c.template_id = ini.get(g, "Template", c.template_id);
    c.comfy_image = ini.get(g, "ComfyImageWorkflow", "");
    c.comfy_audio = ini.get(g, "ComfyAudioWorkflow", "");
    c.audio_in = ini.get(g, "AudioIn", c.audio_in);
    c.caps = (unsigned)ini.get_int(g, "Caps", (int)c.caps);
    c.local = ini.get_bool(g, "Local", c.local);
    s.backends.push_back(c);
  }
  if (!have) {
    // to begin with: the services that need no key
    for (const char *id : {"horde", "beavernet", "koboldcpp"}) {
      const Preset *p = find_preset(id);
      s.backends.push_back(config_from_preset(*p, p->label));
      s.backends.back().key.clear();
    }
  }
  return s;
}

bool save_settings(const Settings &s, const std::string &path) {
  fld::Ini ini;
  ini.load(path);
  for (auto &g : ini.groups())
    if (fld::starts_with(g, kBackendPrefix)) ini.remove_group(g);
  ini.set("General", "Backend", s.last_backend);
  ini.set("General", "Theme", s.theme);
  ini.set("Persona", "Name", s.persona.name);
  ini.set("Persona", "Description", replace_all(s.persona.description, "\n", "\\n"));
  ini.set("Persona", "Picture", s.persona.picture);
  for (auto &c : s.backends) {
    std::string g = kBackendPrefix + c.name;
    ini.set(g, "Preset", c.preset);
    ini.set(g, "Type", type_id(c.type));
    ini.set(g, "URL", c.url);
    ini.set(g, "Model", c.model);
    ini.set(g, "ImageModel", c.image_model);
    ini.set(g, "SpeechModel", c.speech_model);
    ini.set(g, "TranscribeModel", c.transcribe_model);
    ini.set(g, "Voice", c.voice);
    ini.set(g, "Template", c.template_id);
    ini.set(g, "ComfyImageWorkflow", c.comfy_image);
    ini.set(g, "ComfyAudioWorkflow", c.comfy_audio);
    ini.set(g, "AudioIn", c.audio_in);
    ini.set_int(g, "Caps", (int)c.caps);
    ini.set_bool(g, "Local", c.local);
  }
  return ini.save(path);
}

BackendConfig *find_backend(Settings &s, const std::string &name) {
  for (auto &b : s.backends)
    if (b.name == name) return &b;
  return nullptr;
}

// ---- characters -------------------------------------------------------------

std::vector<CharInfo> list_characters(const std::string &dir) {
  std::vector<CharInfo> out;
  for (auto &f : fld::list_dir(dir)) {
    std::string e = fld::extension(f);
    if (e != "png" && e != "json") continue;
    Card card;
    std::string png, err;
    if (!load_character(dir + "/" + f, card, png, err)) continue;
    out.push_back({f, card.name.empty() ? f : card.name});
  }
  std::sort(out.begin(), out.end(),
            [](const CharInfo &a, const CharInfo &b) { return fld::natural_compare(a.name, b.name) < 0; });
  return out;
}

bool load_character(const std::string &path, Card &card, std::string &png, std::string &err) {
  std::string bytes;
  png.clear();
  if (!fld::read_file(path, bytes, 64u << 20)) {
    err = _("the file could not be read");
    return false;
  }
  if (!read_card(bytes, card, err)) return false;
  if (bytes.compare(0, 4, "\x89PNG") == 0) png = bytes;
  return true;
}

bool save_character(const std::string &dir, const Card &card, const std::string &png, std::string &file,
                    std::string &err) {
  fld::mkdir_p(dir, 0700);
  std::string data, ext;
  if (!png.empty()) {
    data = card_to_png(png, card);
    ext = "png";
    if (data.empty()) {
      err = _("the picture is not a PNG");
      return false;
    }
  } else {
    data = card_to_json(card, false);
    ext = "json";
  }
  std::string old = file;
  if (file.empty() || fld::extension(file) != ext)
    file = fld::basename(fld::unique_name(dir, slug(card.name) + "." + ext));
  std::string path = dir + "/" + file, tmp = path + ".tmp";
  if (!fld::write_file(tmp, data) || rename(tmp.c_str(), path.c_str()) != 0) {
    err = _("the card could not be saved");
    return false;
  }
  if (!old.empty() && old != file) unlink((dir + "/" + old).c_str());
  return true;
}

} // namespace aichat
