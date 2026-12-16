#include "fld/i18n.h"
#include "backend.h"

#include <cctype>
#include <cstring>
#include <cstdio>
#include <ctime>
#include <unistd.h>

#include "codec.h"
#include "fld/util.h"

namespace aichat {

const char *type_id(Type t) {
  switch (t) {
  case Type::Anthropic: return "anthropic";
  case Type::Horde: return "horde";
  case Type::Kobold: return "koboldcpp";
  case Type::A1111: return "automatic1111";
  case Type::Comfy: return "comfyui";
  default: return "openai";
  }
}

Type type_from_id(const std::string &s) {
  for (Type t : {Type::Anthropic, Type::Horde, Type::Kobold, Type::A1111, Type::Comfy})
    if (s == type_id(t)) return t;
  return Type::OpenAI;
}

const std::vector<Preset> &presets() {
  static const unsigned chat = CapChat;
  static const std::vector<Preset> p = {
      {"openai", "OpenAI", Type::OpenAI, "https://api.openai.com/v1", "", false,
       chat | CapVision | CapPdf | CapAudioIn | CapImage | CapImageEdit | CapSpeech | CapTranscribe, "OPENAI_API_KEY",
       "gpt-image-1", "gpt-4o-mini-tts", "whisper-1", "", N_("ChatGPT's models, pictures and speech. Needs an API key.")},
      {"anthropic", "Claude (Anthropic)", Type::Anthropic, "https://api.anthropic.com/v1", "claude-opus-5-5", false,
       chat | CapVision | CapPdf, "ANTHROPIC_API_KEY", "", "", "", "", N_("Claude. Needs an API key.")},
      {"deepseek", "DeepSeek", Type::OpenAI, "https://api.deepseek.com/v1", "deepseek-chat", false, chat,
       "DEEPSEEK_API_KEY", "", "", "", "", N_("DeepSeek's chat and reasoning models. Needs an API key.")},
      {"gemini", "Google Gemini", Type::OpenAI, "https://generativelanguage.googleapis.com/v1beta/openai", "", false,
       chat | CapVision | CapAudioIn, "GEMINI_API_KEY", "", "", "", "",
       N_("Gemini, through Google's OpenAI-style API. Needs an API key.")},
      {"openrouter", "OpenRouter", Type::OpenAI, "https://openrouter.ai/api/v1", "", false, chat | CapVision | CapPdf,
       "OPENROUTER_API_KEY", "", "", "", "", N_("Many companies' models behind one key.")},
      {"mistral", "Mistral", Type::OpenAI, "https://api.mistral.ai/v1", "", false, chat | CapVision, "MISTRAL_API_KEY",
       "", "", "", "", N_("Mistral's models. Needs an API key.")},
      {"groq", "Groq", Type::OpenAI, "https://api.groq.com/openai/v1", "", false, chat | CapAudioIn | CapTranscribe,
       "GROQ_API_KEY", "", "", "whisper-large-v3", "", N_("Fast open models. Needs an API key.")},
      {"beavernet", "BeaverNet", Type::OpenAI, "https://net.beaverai.org/v1", "", false, chat, "", "", "", "", "",
       N_("Community-run models for chat and role-play.")},
      {"horde", "AI Horde", Type::Horde, "https://aihorde.net/api/v2", "", false, chat | CapImage | CapImageEdit, "",
       "", "", "", "0000000000",
       N_("Text and pictures made by volunteers' computers. Free; a key from aihorde.net moves you up the queue.")},
      {"koboldcpp", "KoboldCpp", Type::Kobold, "http://localhost:5001", "", true,
       chat | CapVision | CapImage | CapImageEdit | CapSpeech | CapAudioIn | CapTranscribe, "", "", "", "", "",
       N_("Models on this computer, with KoboldCpp running.")},
      {"local", N_("Local server (llama.cpp, Ollama, LM Studio)"), Type::OpenAI, "http://localhost:8080/v1", "", true,
       chat | CapVision, "", "", "", "", "", N_("Any server on this computer or network with an OpenAI-style API.")},
      {"automatic1111", "Automatic1111 / Forge", Type::A1111, "http://127.0.0.1:7860", "", true,
       CapImage | CapImageEdit, "", "", "", "", "", N_("Stable Diffusion pictures (start it with --api).")},
      {"comfyui", "ComfyUI", Type::Comfy, "http://127.0.0.1:8188", "", true, CapImage | CapImageEdit | CapAudio, "", "",
       "", "", "", N_("Pictures, music and sound from ComfyUI workflows.")},
      {"custom", N_("Other OpenAI-style service"), Type::OpenAI, "", "", false, chat | CapVision, "", "", "", "", "",
       N_("Any service with an OpenAI-style API: give its address.")},
  };
  return p;
}

const Preset *find_preset(const std::string &id) {
  for (auto &p : presets())
    if (id == p.id) return &p;
  return nullptr;
}

BackendConfig config_from_preset(const Preset &p, const std::string &name) {
  BackendConfig c;
  c.name = name;
  c.preset = p.id;
  c.type = p.type;
  c.url = p.url;
  c.model = p.model;
  c.local = p.local;
  c.caps = p.caps;
  c.image_model = p.image_model;
  c.speech_model = p.speech_model;
  c.transcribe_model = p.transcribe_model;
  c.key = p.default_key;
  c.template_id = "chatml";
  if (p.caps & CapAudioIn) c.audio_in = (p.caps & CapTranscribe) ? "transcribe" : "inline";
  return c;
}

bool can(const BackendConfig &c, Mode m) {
  switch (m) {
  case Mode::Image: return c.caps & CapImage;
  case Mode::Audio: return c.caps & CapAudio;
  case Mode::Speech: return c.caps & CapSpeech;
  default: return c.caps & CapChat;
  }
}

std::string join_url(const std::string &base, const std::string &path) {
  std::string b = base;
  while (!b.empty() && b.back() == '/') b.pop_back();
  return b + (path.empty() || path[0] == '/' ? path : "/" + path);
}

std::vector<std::string> auth_headers(const BackendConfig &c) {
  std::vector<std::string> h;
  switch (c.type) {
  case Type::Anthropic:
    if (!c.key.empty()) h.push_back("x-api-key: " + c.key);
    h.push_back(std::string("anthropic-version: ") + kAnthropicVersion);
    break;
  case Type::Horde:
    h.push_back("apikey: " + (c.key.empty() ? std::string("0000000000") : c.key));
    h.push_back("Client-Agent: fl-ai-chat:1.0:fldesktop");
    break;
  case Type::A1111:
    // --api-auth user:password
    if (!c.key.empty()) h.push_back("Authorization: Basic " + base64_encode(c.key));
    break;
  default:
    if (!c.key.empty()) h.push_back("Authorization: Bearer " + c.key);
  }
  return h;
}

std::string error_message(const HttpResponse &r) {
  if (r.cancelled) return _("Stopped.");
  // refused before anything was sent: the whole sentence
  if (r.status == 0 && r.refused) return r.error;
  if (r.status == 0) return r.error.empty() ? _("The service did not answer.") : fld::format(_("The service did not answer: %s"), {r.error});
  std::string msg;
  fld::Json j;
  std::string body = fld::trim(r.body);
  // a streamed error can come as "data: {...}" or an SSE "event: error"
  size_t brace = body.find('{');
  if (brace != std::string::npos && fld::Json::parse(body.substr(brace), j) && j.is_object()) {
    const fld::Json &e = j["error"];
    if (e.is_string())
      msg = e.as_string();
    else if (e.is_object() && e["message"].is_string())
      msg = e["message"].as_string();
    else if (j["message"].is_string())
      msg = j["message"].as_string();
    else if (j["detail"].is_string())
      msg = j["detail"].as_string();
    else if (j["detail"].is_array() && !j["detail"].items().empty() && j["detail"].items()[0]["msg"].is_string())
      msg = j["detail"].items()[0]["msg"].as_string();
  }
  if (msg.empty() && !body.empty() && body[0] != '<') msg = utf8_cut(body, 300);
  std::string head;
  switch (r.status) {
  case 401: head = _("The API key was refused"); break;
  case 402: head = _("The account has no credit left"); break;
  case 403: head = _("Not allowed"); break;
  case 404: head = _("Not found (check the address and the model)"); break;
  case 413: head = _("Too much was sent"); break;
  case 429: head = _("Too many requests or no credit left: try again later"); break;
  default: head = fld::format(_("The service said no (HTTP %s)"), {std::to_string(r.status)});
  }
  if (msg.empty()) return head + ".";
  msg = fld::trim(msg);
  if (!msg.empty() && !strchr(".!?", msg.back())) msg += ".";
  return head + ": " + msg;
}

Attachment save_media(const std::string &dir, const std::string &stem, const std::string &bytes,
                      const std::string &mime) {
  fld::mkdir_p(dir, 0700);
  char t[32];
  time_t now = time(nullptr);
  struct tm tm;
  localtime_r(&now, &tm);
  strftime(t, sizeof t, "%Y%m%d-%H%M%S", &tm);
  std::string path = fld::unique_name(dir, stem + "-" + t + "." + extension_for_mime(mime));
  Attachment a;
  if (!fld::write_file(path, bytes)) return a;
  a = attachment_for(path);
  if (a.mime == "application/octet-stream") {
    a.mime = mime;
    a.kind = kind_for_mime(mime);
  }
  return a;
}

// The type a file's first bytes show
static std::string sniff(const std::string &b) {
  if (b.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0) return "image/png";
  if (b.compare(0, 3, "\xff\xd8\xff") == 0) return "image/jpeg";
  if (b.size() > 12 && b.compare(0, 4, "RIFF") == 0 && b.compare(8, 4, "WEBP") == 0) return "image/webp";
  if (b.size() > 12 && b.compare(0, 4, "RIFF") == 0 && b.compare(8, 4, "WAVE") == 0) return "audio/wav";
  if (b.compare(0, 4, "GIF8") == 0) return "image/gif";
  if (b.compare(0, 4, "fLaC") == 0) return "audio/flac";
  if (b.compare(0, 4, "OggS") == 0) return "audio/ogg";
  if (b.compare(0, 3, "ID3") == 0 ||
      (b.size() > 1 && (unsigned char)b[0] == 0xff && ((unsigned char)b[1] & 0xe0) == 0xe0))
    return "audio/mpeg";
  return "";
}

bool same_origin(const std::string &a, const std::string &b) {
  auto origin = [](const std::string &u) {
    size_t scheme = u.find("://");
    if (scheme == std::string::npos) return std::string();
    size_t end = u.find_first_of("/?#", scheme + 3);
    return fld::lower(u.substr(0, end));
  };
  std::string oa = origin(a);
  return !oa.empty() && oa == origin(b);
}

bool download_media(Http &http, const BackendConfig &c, const std::string &url, const std::string &dir,
                    const std::string &stem, const std::string &mime_hint, Attachment &out, std::string &err) {
  HttpRequest r;
  r.url = url;
  r.local = c.local;
  // only the service's own address gets its key
  if (same_origin(url, c.url)) r.headers = auth_headers(c);
  HttpResponse resp = http.run(r);
  if (!resp.ok()) {
    err = error_message(resp);
    return false;
  }
  std::string mime = sniff(resp.body);
  out = save_media(dir, stem, resp.body, mime.empty() ? mime_hint : mime);
  if (out.path.empty()) err = _("the file could not be saved");
  return !out.path.empty();
}

static std::string strip_xml(const std::string &xml, const std::vector<std::string> &breaks) {
  std::string s = xml;
  for (auto &b : breaks) s = replace_all(s, b, b + "\n");
  std::string out;
  bool tag = false;
  for (char ch : s) {
    if (ch == '<')
      tag = true;
    else if (ch == '>')
      tag = false;
    else if (!tag)
      out += ch;
  }
  // the newlines were put after the tags, which are gone now
  out = replace_all(out, "&lt;", "<");
  out = replace_all(out, "&gt;", ">");
  out = replace_all(out, "&quot;", "\"");
  out = replace_all(out, "&apos;", "'");
  out = replace_all(out, "&#39;", "'");
  out = replace_all(out, "&nbsp;", " ");
  return replace_all(out, "&amp;", "&");
}

static bool unzip_member(const std::string &path, const std::string &member, std::string &out) {
  if (!fld::which("unzip").empty() && fld::run_capture({"unzip", "-p", path, member}, out) == 0 && !out.empty())
    return true;
  return !fld::which("bsdtar").empty() && fld::run_capture({"bsdtar", "-xOf", path, member}, out) == 0 && !out.empty();
}

bool document_text(const std::string &path, const std::string &mime, std::string &text, std::string &err) {
  text.clear();
  std::string raw;
  if (mime == "application/pdf") {
    if (fld::which("pdftotext").empty()) {
      err = "pdftotext (from poppler-utils) is needed to read PDFs for this service";
      return false;
    }
    if (fld::run_capture({"pdftotext", "-layout", "-enc", "UTF-8", path, "-"}, text) != 0) {
      err = "the PDF could not be read";
      return false;
    }
  } else if (fld::starts_with(mime, "application/vnd.oasis")) {
    if (!unzip_member(path, "content.xml", raw)) {
      err = _("the document could not be read (unzip is needed)");
      return false;
    }
    text = strip_xml(raw, {"</text:p>", "</text:h>", "<text:line-break/>"});
  } else if (fld::starts_with(mime, "application/vnd.openxml")) {
    if (!unzip_member(path, "word/document.xml", raw)) {
      err = _("the document could not be read (unzip is needed)");
      return false;
    }
    text = strip_xml(replace_all(raw, "<w:tab/>", "\t"), {"</w:p>"});
  } else if (mime == "text/html" || mime == "text/xml") {
    if (!fld::read_file(path, raw, 8u << 20)) return false;
    text = strip_xml(raw, {"</p>", "<br>", "<br/>", "</div>", "</h1>", "</h2>", "</h3>", "</li>", "</tr>"});
  } else {
    if (!fld::read_file(path, text, 8u << 20)) {
      err = _("the file could not be read");
      return false;
    }
    if (text.find('\0') != std::string::npos) {
      err = _("it is not text");
      return false;
    }
  }
  if (fld::trim(text).empty()) {
    err = _("there is no text in it");
    return false;
  }
  // very long documents are cut, and the model is told
  const size_t limit = 400000;
  if (text.size() > limit) text = utf8_cut(text, limit) + "\n[… the rest of the document was left out]";
  return true;
}

static bool transcript(const Job &job, Http &http, const Attachment &a, std::string &text, std::string &err) {
  // written out once, next to the recording
  std::string cache = a.path + ".transcript.txt";
  if (fld::read_file(cache, text) && !text.empty()) return true;
  bool ok = job.cfg.type == Type::Kobold ? kobold_transcribe(job.cfg, http, a.path, text, err)
                                         : openai_transcribe(job.cfg, http, a.path, text, err);
  if (ok) fld::write_file(cache, text);
  return ok;
}

bool prepare_turns(const Job &job, Http &http, std::vector<PTurn> &out, std::string &err) {
  out.clear();
  const BackendConfig &c = job.cfg;
  for (auto &t : job.prompt.turns) {
    PTurn pt;
    pt.role = t.role;
    pt.source = t.source;
    std::string docs;
    for (auto &f : t.files) {
      std::string data;
      if (f.kind == Kind::Image) {
        if (!(c.caps & CapVision)) {
          err = c.name + " cannot look at pictures (" + f.name + ").";
          return false;
        }
        if (!fld::read_file(f.path, data, 20u << 20)) {
          err = f.name + " could not be read, or is larger than 20 MB.";
          return false;
        }
        pt.parts.push_back({Part::Image, "", f.mime, f.name, base64_encode(data)});
      } else if (f.kind == Kind::Audio) {
        if (!(c.caps & CapAudioIn) || c.audio_in.empty()) {
          err = c.name + " cannot listen to recordings (" + f.name + ").";
          return false;
        }
        if (c.audio_in == "transcribe") {
          std::string said, e;
          if (http.cancelled()) return false;
          if (job.events_status) job.events_status(fld::format(_("Writing out %s…"), {f.name}));
          if (!transcript(job, http, f, said, e)) {
            err = f.name + " could not be written out: " + e;
            return false;
          }
          docs += "[The recording " + f.name + " says:]\n" + fld::trim(said) + "\n\n";
        } else {
          if (!fld::read_file(f.path, data, 25u << 20)) {
            err = f.name + " could not be read, or is larger than 25 MB.";
            return false;
          }
          pt.parts.push_back({Part::Audio, "", f.mime, f.name, base64_encode(data)});
        }
      } else if (f.kind == Kind::Document) {
        if (f.mime == "application/pdf" && (c.caps & CapPdf)) {
          if (!fld::read_file(f.path, data, 30u << 20)) {
            err = f.name + " could not be read, or is larger than 30 MB.";
            return false;
          }
          pt.parts.push_back({Part::Pdf, "", f.mime, f.name, base64_encode(data)});
          continue;
        }
        std::string text, e;
        if (!document_text(f.path, f.mime, text, e)) {
          err = f.name + ": " + e + ".";
          return false;
        }
        docs += "<document name=\"" + f.name + "\">\n" + text + "\n</document>\n\n";
      } else {
        err = f.name + " is not a kind of file that can be sent.";
        return false;
      }
    }
    std::string text = docs + t.text;
    if (!text.empty()) pt.parts.push_back({Part::Text, text, "", "", ""});
    if (!pt.parts.empty()) out.push_back(pt);
  }
  return true;
}

Prompt prepared_prompt(const Prompt &p, const std::vector<PTurn> &turns) {
  Prompt out = p;
  for (auto &t : out.turns) {
    if (!t.source) continue;
    for (auto &pt : turns) {
      if (pt.source != t.source) continue;
      std::string text;
      for (auto &part : pt.parts)
        if (part.t == Part::Text) text += (text.empty() ? "" : "\n\n") + part.text;
      t.text = text;
    }
  }
  return out;
}

std::vector<std::string> last_images(const std::vector<PTurn> &turns, size_t n) {
  std::vector<std::string> out;
  for (auto it = turns.rbegin(); it != turns.rend() && out.empty(); ++it)
    for (auto &part : it->parts)
      if (part.t == Part::Image && out.size() < n) out.push_back(part.data);
  return out;
}

void nap(Http &http, double seconds) {
  for (int i = 0; i < (int)(seconds * 10) && !http.cancelled(); i++) usleep(100000);
}

std::string url_encode(const std::string &s) {
  static const char hex[] = "0123456789ABCDEF";
  std::string out;
  for (unsigned char c : s) {
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
      out += (char)c;
    else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 15];
    }
  }
  return out;
}

Result generate(const Job &job, Http &http, const Events &ev) {
  Result r;
  const BackendConfig &c = job.cfg;
  if (!can(c, job.mode)) {
    r.error = c.name + " cannot do that.";
    return r;
  }
  if (c.url.empty()) {
    r.error = fld::format(_("Give %s's address in Services."), {c.name});
    return r;
  }
  switch (job.mode) {
  case Mode::Chat: {
    std::vector<PTurn> turns;
    Job j = job;
    j.events_status = ev.status;
    if (!prepare_turns(j, http, turns, r.error)) {
      if (http.cancelled()) r.error = _("Stopped.");
      return r;
    }
    switch (c.type) {
    case Type::Anthropic: return anthropic_chat(job, turns, http, ev);
    case Type::Kobold: return kobold_chat(job, turns, http, ev);
    case Type::Horde: return horde_chat(job, turns, http, ev);
    case Type::OpenAI: return openai_chat(job, turns, http, ev);
    default: break;
    }
    break;
  }
  case Mode::Image:
    switch (c.type) {
    case Type::OpenAI: return openai_image(job, http, ev);
    case Type::Horde: return horde_image(job, http, ev);
    case Type::Kobold:
    case Type::A1111: return a1111_image(job, http, ev);
    case Type::Comfy: return comfy_generate(job, http, ev);
    default: break;
    }
    break;
  case Mode::Audio:
    if (c.type == Type::Comfy) return comfy_generate(job, http, ev);
    break;
  case Mode::Speech:
    if (c.type == Type::OpenAI) return openai_speech(job, http, ev);
    if (c.type == Type::Kobold) return kobold_speech(job, http, ev);
    break;
  }
  r.error = c.name + " cannot do that.";
  return r;
}

bool list_models(const BackendConfig &c, Mode mode, Http &http, std::vector<std::string> &models, std::string &err) {
  models.clear();
  if (c.url.empty()) {
    err = "no address";
    return false;
  }
  switch (c.type) {
  case Type::Anthropic: return anthropic_models(c, http, models, err);
  case Type::Kobold: return kobold_models(c, http, models, err);
  case Type::A1111: return a1111_models(c, http, models, err);
  case Type::Horde: return horde_models(c, mode, http, models, err);
  case Type::Comfy: return comfy_models(c, http, models, err);
  default: return openai_models(c, http, models, err);
  }
}

} // namespace aichat
