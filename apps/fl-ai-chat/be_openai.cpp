// OpenAI's API, and the many services and local servers that speak it
#include "fld/i18n.h"
#include <algorithm>
#include <unistd.h>

#include "backend.h"
#include "codec.h"
#include "fld/util.h"

namespace aichat {

void ThinkSplit::add(const std::string &piece, std::string &text, std::string &thinking) {
  buf_ += piece;
  if (state_ == Start) {
    size_t i = buf_.find_first_not_of(" \t\r\n");
    if (i == std::string::npos) return;
    std::string rest = buf_.substr(i);
    if (rest.size() < 7 && std::string("<think>").compare(0, rest.size(), rest) == 0) return; // not known yet
    if (fld::starts_with(rest, "<think>")) {
      state_ = Think;
      buf_ = rest.substr(7);
    } else {
      state_ = Text;
    }
  }
  if (state_ == Think) {
    size_t end = buf_.find("</think>");
    if (end == std::string::npos) {
      // keep what could be the start of </think>
      size_t keep = std::min<size_t>(buf_.size(), 7);
      thinking += buf_.substr(0, buf_.size() - keep);
      buf_ = buf_.substr(buf_.size() - keep);
      return;
    }
    thinking += buf_.substr(0, end);
    buf_ = buf_.substr(end + 8);
    size_t i = buf_.find_first_not_of(" \t\r\n");
    buf_ = i == std::string::npos ? "" : buf_.substr(i);
    state_ = Text;
  }
  if (state_ == Text) {
    text += buf_;
    buf_.clear();
  }
}

void ThinkSplit::finish(std::string &text, std::string &thinking) {
  if (state_ == Think)
    thinking += buf_;
  else
    text += buf_;
  buf_.clear();
}

void append_after(std::vector<PTurn> &turns, const std::string &after) {
  if (fld::trim(after).empty()) return;
  for (int i = (int)turns.size() - 1; i >= 0; i--) {
    if (turns[i].role != "user") continue;
    turns[i].parts.push_back({Part::Text, after, "", "", ""});
    return;
  }
  PTurn t;
  t.role = "user";
  t.parts.push_back({Part::Text, after, "", "", ""});
  turns.push_back(t);
}

static std::string audio_format(const std::string &mime) {
  if (mime == "audio/mpeg" || mime == "audio/mp3") return "mp3";
  if (mime == "audio/wav" || mime == "audio/x-wav") return "wav";
  return extension_for_mime(mime);
}

fld::Json openai_messages(const std::string &system, const std::vector<PTurn> &turns_in, const std::string &after) {
  std::vector<PTurn> turns = turns_in;
  append_after(turns, after);
  fld::Json msgs = fld::Json::array();
  if (!system.empty()) msgs.push(fld::Json::object().set("role", "system").set("content", system));
  for (auto &t : turns) {
    fld::Json m = fld::Json::object();
    m.set("role", t.role);
    std::string only_text;
    bool plain = true;
    for (auto &p : t.parts) {
      if (p.t != Part::Text)
        plain = false;
      else
        only_text += (only_text.empty() ? "" : "\n\n") + p.text;
    }
    if (plain) {
      m.set("content", only_text);
    } else {
      fld::Json content = fld::Json::array();
      for (auto &p : t.parts) {
        fld::Json c = fld::Json::object();
        switch (p.t) {
        case Part::Text: c.set("type", "text").set("text", p.text); break;
        case Part::Image:
          c.set("type", "image_url")
              .set("image_url", fld::Json::object().set("url", "data:" + p.mime + ";base64," + p.data));
          break;
        case Part::Pdf:
          c.set("type", "file")
              .set("file", fld::Json::object()
                               .set("filename", p.name)
                               .set("file_data", "data:application/pdf;base64," + p.data));
          break;
        case Part::Audio:
          c.set("type", "input_audio")
              .set("input_audio", fld::Json::object().set("data", p.data).set("format", audio_format(p.mime)));
          break;
        }
        content.push(c);
      }
      m.set("content", content);
    }
    msgs.push(m);
  }
  return msgs;
}

fld::Json openai_chat_body(const BackendConfig &c, const std::string &model, const Params &p,
                           const fld::Json &messages) {
  fld::Json b = fld::Json::object();
  b.set("model", model);
  b.set("messages", messages);
  b.set("stream", true);
  if (p.max_tokens > 0) b.set(c.preset == "openai" ? "max_completion_tokens" : "max_tokens", p.max_tokens);
  if (p.temperature >= 0) b.set("temperature", p.temperature);
  if (p.top_p >= 0) b.set("top_p", p.top_p);
  // samplers only local servers (llama.cpp, Ollama, LM Studio) take
  if (c.local || c.preset == "custom") {
    if (p.top_k >= 0) b.set("top_k", p.top_k);
    if (p.min_p >= 0) b.set("min_p", p.min_p);
    if (p.rep_pen >= 0) b.set("repeat_penalty", p.rep_pen);
  }
  return b;
}

bool openai_delta(const std::string &data, std::string &text, std::string &reasoning, std::string &finish,
                  std::string &err) {
  fld::Json j;
  if (!fld::Json::parse(data, j) || !j.is_object()) return false;
  if (j.has("error")) {
    HttpResponse r;
    r.status = 500;
    r.body = data;
    const fld::Json &e = j["error"];
    err = e.is_object() && e["message"].is_string() ? e["message"].as_string()
                                                    : (e.is_string() ? e.as_string() : error_message(r));
    return true;
  }
  const fld::Json &choices = j["choices"];
  if (!choices.is_array() || choices.items().empty()) return true; // usage and other chunks
  const fld::Json &c = choices.items()[0];
  const fld::Json &d = c["delta"].is_object() ? c["delta"] : c["message"];
  if (d["content"].is_string()) text += d["content"].as_string();
  if (d["reasoning_content"].is_string())
    reasoning += d["reasoning_content"].as_string();
  else if (d["reasoning"].is_string())
    reasoning += d["reasoning"].as_string();
  if (c["finish_reason"].is_string()) finish = c["finish_reason"].as_string();
  return true;
}

static std::string finish_note(const std::string &finish) {
  if (finish == "length") return _("The reply reached the length limit.");
  if (finish == "content_filter") return _("The service's filter stopped the reply.");
  return "";
}

Result openai_chat(const Job &job, const std::vector<PTurn> &turns, Http &http, const Events &ev) {
  Result res;
  if (job.model.empty()) {
    res.error = _("Choose a model first.");
    return res;
  }
  HttpRequest r;
  r.method = "POST";
  r.url = join_url(job.cfg.url, "/chat/completions");
  r.local = job.cfg.local;
  r.stream = true;
  r.headers = auth_headers(job.cfg);
  r.headers.push_back("Content-Type: application/json");
  r.headers.push_back("Accept: text/event-stream");
  r.body = openai_chat_body(job.cfg, job.model, job.params, openai_messages(job.prompt.system, turns, job.prompt.after))
               .dump();
  SseParser sse;
  ThinkSplit split;
  std::string finish, stream_err;
  bool events = false;
  auto handle = [&](const std::string &data) {
    if (data == "[DONE]") return;
    std::string piece, think, t, th;
    if (!openai_delta(data, piece, think, finish, stream_err)) return;
    events = true;
    split.add(piece, t, th);
    think += th;
    if (!think.empty()) {
      res.reasoning += think;
      if (ev.reasoning) ev.reasoning(think);
    }
    if (!t.empty()) {
      res.text += t;
      if (ev.text) ev.text(t);
    }
  };
  if (ev.status) ev.status(fld::format(_("Waiting for %s…"), {job.cfg.name}));
  HttpResponse resp = http.run(r, [&](const std::string &line) {
    if (sse.feed(line)) handle(sse.data);
  });
  if (sse.finish()) handle(sse.data);
  std::string t, th;
  split.finish(t, th);
  res.text += t;
  res.reasoning += th;
  if (!t.empty() && ev.text) ev.text(t);
  if (!resp.cancelled && !resp.ok()) {
    res.error = error_message(resp);
    return res;
  }
  if (!events && !resp.cancelled) {
    // a server that did not stream: the whole reply at once
    std::string body = fld::trim(resp.body);
    if (openai_delta(body, res.text, res.reasoning, finish, stream_err) && !res.text.empty() && ev.text)
      ev.text(res.text);
  }
  if (!stream_err.empty()) {
    res.error = stream_err;
    if (res.text.empty()) return res;
  }
  res.ok = true;
  res.note = resp.cancelled ? _("Stopped.") : finish_note(finish);
  return res;
}

static std::string size_of(const Params &p) {
  if (p.width <= 0 || p.height <= 0) return "";
  return std::to_string(p.width) + "x" + std::to_string(p.height);
}

Result openai_image(const Job &job, Http &http, const Events &ev) {
  Result res;
  const BackendConfig &c = job.cfg;
  std::string model = !job.model.empty() ? job.model : c.image_model;
  HttpRequest r;
  r.method = "POST";
  r.local = c.local;
  r.headers = auth_headers(c);
  const Attachment *init = nullptr;
  for (auto &a : job.inputs)
    if (a.kind == Kind::Image) init = &a;
  if (init && (c.caps & CapImageEdit)) {
    r.url = join_url(c.url, "/images/edits");
    r.form = {{"prompt", job.text}, {"image", "@" + init->path + ";type=" + init->mime}};
    if (!model.empty()) r.form.push_back({"model", model});
    if (job.params.count > 1) r.form.push_back({"n", std::to_string(job.params.count)});
    if (!size_of(job.params).empty()) r.form.push_back({"size", size_of(job.params)});
  } else {
    r.url = join_url(c.url, "/images/generations");
    r.headers.push_back("Content-Type: application/json");
    fld::Json b = fld::Json::object();
    if (!model.empty()) b.set("model", model);
    b.set("prompt", job.text);
    if (job.params.count > 1) b.set("n", job.params.count);
    if (!size_of(job.params).empty()) b.set("size", size_of(job.params));
    r.body = b.dump();
  }
  if (ev.status) ev.status(_("Drawing…"));
  HttpResponse resp = http.run(r);
  if (!resp.ok()) {
    res.error = error_message(resp);
    return res;
  }
  fld::Json j;
  if (!fld::Json::parse(resp.body, j)) {
    res.error = _("The reply could not be read.");
    return res;
  }
  for (auto &d : j["data"].items()) {
    std::string bytes;
    if (d["b64_json"].is_string() && base64_decode(d["b64_json"].as_string(), bytes)) {
      Attachment a = save_media(job.media_dir, "image", bytes, "image/png");
      if (!a.path.empty()) res.files.push_back(a);
    } else if (d["url"].is_string()) {
      Attachment a;
      std::string e;
      if (download_media(http, c, d["url"].as_string(), job.media_dir, "image", "image/png", a, e))
        res.files.push_back(a);
      else
        res.error = e;
    }
    if (d["revised_prompt"].is_string()) res.text = d["revised_prompt"].as_string();
  }
  res.ok = !res.files.empty();
  if (!res.ok && res.error.empty()) res.error = _("The service sent no picture.");
  return res;
}

Result openai_speech(const Job &job, Http &http, const Events &ev) {
  Result res;
  const BackendConfig &c = job.cfg;
  fld::mkdir_p(job.media_dir, 0700);
  std::string path = fld::unique_name(job.media_dir, "speech-" + new_id() + ".mp3");
  HttpRequest r;
  r.method = "POST";
  r.url = join_url(c.url, "/audio/speech");
  r.local = c.local;
  r.headers = auth_headers(c);
  r.headers.push_back("Content-Type: application/json");
  r.output = path;
  std::string voice = !job.params.voice.empty() ? job.params.voice : (c.voice.empty() ? "alloy" : c.voice);
  fld::Json b = fld::Json::object();
  b.set("model", c.speech_model.empty() ? std::string("tts-1") : c.speech_model);
  b.set("input", job.text);
  b.set("voice", voice);
  b.set("response_format", "mp3");
  r.body = b.dump();
  if (ev.status) ev.status(_("Reading it aloud…"));
  HttpResponse resp = http.run(r);
  if (!resp.ok()) {
    fld::read_file(path, resp.body, 1u << 20);
    unlink(path.c_str());
    res.error = error_message(resp);
    return res;
  }
  res.files.push_back(attachment_for(path));
  res.ok = true;
  return res;
}

bool openai_transcribe(const BackendConfig &c, Http &http, const std::string &path, std::string &text,
                       std::string &err) {
  HttpRequest r;
  r.method = "POST";
  r.url = join_url(c.url, "/audio/transcriptions");
  r.local = c.local;
  r.headers = auth_headers(c);
  r.form = {{"file", "@" + path + ";type=" + mime_for(path)},
            {"model", c.transcribe_model.empty() ? std::string("whisper-1") : c.transcribe_model}};
  HttpResponse resp = http.run(r);
  fld::Json j;
  if (!resp.ok() || !fld::Json::parse(resp.body, j) || !j["text"].is_string()) {
    err = resp.ok() ? _("the reply could not be read") : error_message(resp);
    return false;
  }
  text = j["text"].as_string();
  return true;
}

bool openai_models(const BackendConfig &c, Http &http, std::vector<std::string> &models, std::string &err) {
  HttpRequest r;
  r.url = join_url(c.url, "/models");
  r.local = c.local;
  r.timeout = 30;
  r.headers = auth_headers(c);
  HttpResponse resp = http.run(r);
  fld::Json j;
  if (!resp.ok() || !fld::Json::parse(resp.body, j)) {
    err = resp.ok() ? _("the list of models could not be read") : error_message(resp);
    return false;
  }
  const fld::Json &list = j["data"].is_array() ? j["data"] : j["models"];
  for (auto &m : list.items()) {
    std::string id = m["id"].is_string() ? m["id"].as_string() : m["name"].as_string();
    if (fld::starts_with(id, "models/")) id = id.substr(7); // Gemini
    if (!id.empty()) models.push_back(id);
  }
  std::sort(models.begin(), models.end());
  if (models.empty()) err = _("the service lists no models");
  return !models.empty();
}

} // namespace aichat
