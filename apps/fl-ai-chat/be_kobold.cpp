// KoboldCpp's own API: text completion with an instruct template, so that
// character chats get the model's own format; speech and writing out
// recordings. Its pictures go through its Automatic1111 API (be_a1111.cpp).
#include "fld/i18n.h"
#include <algorithm>
#include <cctype>
#include <random>
#include <unistd.h>

#include "backend.h"
#include "codec.h"
#include "fld/util.h"

namespace aichat {

fld::Json kobold_body(const std::string &prompt, const Params &p, const std::vector<std::string> &stop,
                      const std::vector<std::string> &images, int max_context) {
  fld::Json b = fld::Json::object();
  b.set("prompt", prompt);
  b.set("max_length", p.max_tokens > 0 ? p.max_tokens : 512);
  if (max_context > 0) b.set("max_context_length", max_context);
  if (p.temperature >= 0) b.set("temperature", p.temperature);
  if (p.top_p >= 0) b.set("top_p", p.top_p);
  if (p.top_k >= 0) b.set("top_k", p.top_k);
  if (p.min_p >= 0) b.set("min_p", p.min_p);
  if (p.rep_pen >= 0) b.set("rep_pen", p.rep_pen);
  fld::Json s = fld::Json::array();
  for (auto &x : stop) s.push(x);
  b.set("stop_sequence", s);
  b.set("trim_stop", true);
  if (!images.empty()) {
    fld::Json im = fld::Json::array();
    for (auto &x : images) im.push(x);
    b.set("images", im);
  }
  return b;
}

static int server_context(const BackendConfig &c, Http &http) {
  HttpRequest r;
  r.url = join_url(c.url, "/api/extra/true_max_context_length");
  r.local = c.local;
  r.timeout = 15;
  r.headers = auth_headers(c);
  HttpResponse resp = http.run(r);
  fld::Json j;
  if (resp.ok() && fld::Json::parse(resp.body, j) && j["value"].as_number() > 0) return (int)j["value"].as_int();
  return 4096;
}

Result kobold_chat(const Job &job, const std::vector<PTurn> &turns, Http &http, const Events &ev) {
  Result res;
  const BackendConfig &c = job.cfg;
  int max_ctx = server_context(c, http);
  int ctx = job.params.context > 0 ? std::min(job.params.context, max_ctx) : max_ctx;
  int reply = job.params.max_tokens > 0 ? job.params.max_tokens : 512;
  Prompt p = prepared_prompt(job.prompt, turns);
  trim_prompt(p, ctx, reply);
  std::vector<std::string> stop;
  std::string raw = to_raw(p, find_template(c.template_id), job.task, stop);
  fld::Json body = kobold_body(raw, job.params, stop, last_images(turns, 4), ctx);
  static std::mt19937 rng(std::random_device{}());
  std::string genkey = "KCPP" + std::to_string(rng() % 100000);
  body.set("genkey", genkey);

  HttpRequest r;
  r.method = "POST";
  r.url = join_url(c.url, "/api/extra/generate/stream");
  r.local = c.local;
  r.stream = true;
  r.headers = auth_headers(c);
  r.headers.push_back("Content-Type: application/json");
  r.body = body.dump();
  SseParser sse;
  ThinkSplit split;
  std::string finish;
  bool first = true;
  auto handle = [&]() {
    fld::Json j;
    if (!fld::Json::parse(sse.data, j)) return;
    std::string tok = j["token"].as_string(), t, th;
    if (j["finish_reason"].is_string()) finish = j["finish_reason"].as_string();
    // the name prefix leaves a space before the reply
    if (first && job.task != Task::Continue) {
      size_t i = tok.find_first_not_of(" \t\n");
      if (i == std::string::npos) return;
      tok = tok.substr(i);
    }
    first = false;
    split.add(tok, t, th);
    if (!th.empty()) {
      res.reasoning += th;
      if (ev.reasoning) ev.reasoning(th);
    }
    if (!t.empty()) {
      res.text += t;
      if (ev.text) ev.text(t);
    }
  };
  if (ev.status)
    ev.status(p.dropped > 0 ? fld::format(_("Writing (the oldest %s messages did not fit)…"), {std::to_string(p.dropped)})
                            : std::string(_("Writing…")));
  HttpResponse resp = http.run(r, [&](const std::string &line) {
    if (sse.feed(line)) handle();
  });
  if (sse.finish()) handle();
  std::string t, th;
  split.finish(t, th);
  res.text += t;
  res.reasoning += th;
  if (!t.empty() && ev.text) ev.text(t);
  if (resp.cancelled) {
    // KoboldCpp goes on writing unless it is told
    Http stop_http;
    HttpRequest a;
    a.method = "POST";
    a.url = join_url(c.url, "/api/extra/abort");
    a.local = c.local;
    a.timeout = 10;
    a.headers = auth_headers(c);
    a.headers.push_back("Content-Type: application/json");
    a.body = fld::Json::object().set("genkey", genkey).dump();
    stop_http.run(a);
    res.ok = true;
    res.note = _("Stopped.");
    return res;
  }
  if (!resp.ok()) {
    res.error = error_message(resp);
    return res;
  }
  // trailing white space and a stop sequence the server left
  while (!res.text.empty() && isspace((unsigned char)res.text.back())) res.text.pop_back();
  res.ok = true;
  if (finish == "length") res.note = _("The reply reached the length limit.");
  return res;
}

Result kobold_speech(const Job &job, Http &http, const Events &ev) {
  Result res;
  const BackendConfig &c = job.cfg;
  fld::mkdir_p(job.media_dir, 0700);
  std::string path = fld::unique_name(job.media_dir, "speech-" + new_id() + ".wav");
  HttpRequest r;
  r.method = "POST";
  r.url = join_url(c.url, "/api/extra/tts");
  r.local = c.local;
  r.headers = auth_headers(c);
  r.headers.push_back("Content-Type: application/json");
  r.output = path;
  std::string voice = !job.params.voice.empty() ? job.params.voice : (c.voice.empty() ? "kobo" : c.voice);
  r.body = fld::Json::object().set("input", job.text).set("voice", voice).dump();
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

bool kobold_transcribe(const BackendConfig &c, Http &http, const std::string &path, std::string &text,
                       std::string &err) {
  std::string data;
  if (!fld::read_file(path, data, 25u << 20)) {
    err = _("it could not be read");
    return false;
  }
  HttpRequest r;
  r.method = "POST";
  r.url = join_url(c.url, "/api/extra/transcribe");
  r.local = c.local;
  r.headers = auth_headers(c);
  r.headers.push_back("Content-Type: application/json");
  r.body = fld::Json::object().set("audio_data", base64_encode(data)).set("prompt", "").set("langcode", "auto").dump();
  HttpResponse resp = http.run(r);
  fld::Json j;
  if (!resp.ok() || !fld::Json::parse(resp.body, j) || !j["text"].is_string()) {
    err = resp.ok() ? _("KoboldCpp sent no text (is a Whisper model loaded?)") : error_message(resp);
    return false;
  }
  text = j["text"].as_string();
  return true;
}

bool kobold_models(const BackendConfig &c, Http &http, std::vector<std::string> &models, std::string &err) {
  HttpRequest r;
  r.url = join_url(c.url, "/api/v1/model");
  r.local = c.local;
  r.timeout = 15;
  r.headers = auth_headers(c);
  HttpResponse resp = http.run(r);
  fld::Json j;
  if (!resp.ok() || !fld::Json::parse(resp.body, j) || !j["result"].is_string()) {
    err = resp.ok() ? _("KoboldCpp's model could not be read") : error_message(resp);
    return false;
  }
  models.push_back(j["result"].as_string());
  return true;
}

} // namespace aichat
