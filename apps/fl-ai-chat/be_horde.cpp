// AI Horde: text and pictures made by volunteers. A request waits in a
// queue; we ask how it is going every few seconds.
#include "fld/i18n.h"
#include <algorithm>
#include <cctype>
#include <unistd.h>

#include "backend.h"
#include "codec.h"
#include "fld/util.h"

namespace aichat {

fld::Json horde_text_body(const std::string &prompt, const Params &p, const std::vector<std::string> &stop,
                          const std::string &model) {
  fld::Json params = fld::Json::object();
  params.set("max_length", p.max_tokens > 0 ? std::min(p.max_tokens, 512) : 300);
  params.set("max_context_length", p.context > 0 ? p.context : 4096);
  params.set("n", 1);
  if (p.temperature >= 0) params.set("temperature", p.temperature);
  if (p.top_p >= 0) params.set("top_p", p.top_p);
  if (p.top_k >= 0) params.set("top_k", p.top_k);
  if (p.min_p >= 0) params.set("min_p", p.min_p);
  if (p.rep_pen >= 0) params.set("rep_pen", p.rep_pen);
  fld::Json s = fld::Json::array();
  for (auto &x : stop) s.push(x);
  params.set("stop_sequence", s);
  fld::Json b = fld::Json::object();
  b.set("prompt", prompt);
  b.set("params", params);
  if (!model.empty()) b.set("models", fld::Json::array().push(model));
  return b;
}

fld::Json horde_image_body(const Job &job, const std::string &init_b64) {
  const Params &p = job.params;
  fld::Json params = fld::Json::object();
  params.set("width", p.width > 0 ? p.width / 64 * 64 : 512);
  params.set("height", p.height > 0 ? p.height / 64 * 64 : 512);
  params.set("steps", p.steps > 0 ? p.steps : 25);
  params.set("cfg_scale", p.cfg > 0 ? p.cfg : 7.0);
  params.set("n", p.count > 0 ? p.count : 1);
  if (!p.sampler.empty()) params.set("sampler_name", p.sampler);
  if (p.seed >= 0) params.set("seed", std::to_string(p.seed));
  if (!init_b64.empty()) params.set("denoising_strength", p.denoise);
  fld::Json b = fld::Json::object();
  // the Horde's way of giving a negative prompt
  b.set("prompt", p.negative.empty() ? job.text : job.text + " ### " + p.negative);
  b.set("params", params);
  b.set("r2", true);
  if (!job.model.empty()) b.set("models", fld::Json::array().push(job.model));
  if (!init_b64.empty()) {
    b.set("source_image", init_b64);
    b.set("source_processing", "img2img");
  }
  return b;
}

std::string horde_wait_text(const fld::Json &s) {
  if (s.has("is_possible") && !s["is_possible"].as_bool()) return _("No volunteer can do this request now.");
  if (s["processing"].as_number() > 0) return _("A volunteer is working on it…");
  int pos = (int)s["queue_position"].as_int(), wait = (int)s["wait_time"].as_int();
  if (pos > 0)
    return wait > 0 ? fld::format(_("In the queue: number %1, about %2 s"), {std::to_string(pos), std::to_string(wait)})
                    : fld::format(_("In the queue: number %s"), {std::to_string(pos)});
  return _("Waiting for a volunteer…");
}

static HttpRequest horde_req(const BackendConfig &c, const std::string &method, const std::string &path) {
  HttpRequest r;
  r.method = method;
  r.url = join_url(c.url, path);
  r.timeout = 60;
  r.headers = auth_headers(c);
  if (method == "POST") r.headers.push_back("Content-Type: application/json");
  return r;
}

// Sends the request and asks after it until it is done; the final status
static bool horde_run(const BackendConfig &c, Http &http, const Events &ev, const std::string &submit,
                      const std::string &check, const std::string &status, const fld::Json &body, fld::Json &out,
                      std::string &err) {
  HttpRequest r = horde_req(c, "POST", submit);
  r.body = body.dump();
  HttpResponse resp = http.run(r);
  fld::Json j;
  if (!resp.ok() || !fld::Json::parse(resp.body, j) || !j["id"].is_string()) {
    err = resp.ok() ? _("The Horde's reply could not be read.") : error_message(resp);
    return false;
  }
  std::string id = j["id"].as_string();
  for (int tries = 0;; tries++) {
    nap(http, tries == 0 ? 1.0 : 2.5);
    if (http.cancelled()) {
      Http h;
      h.run(horde_req(c, "DELETE", status + id));
      err = _("Stopped.");
      return false;
    }
    HttpResponse s = http.run(horde_req(c, "GET", check + id));
    fld::Json st;
    if (!s.ok() || !fld::Json::parse(s.body, st)) {
      if (s.cancelled) continue;
      err = error_message(s);
      return false;
    }
    if (st["faulted"].as_bool()) {
      err = _("The volunteer's computer failed to make it.");
      return false;
    }
    if (st["done"].as_bool()) {
      if (check != status) {
        s = http.run(horde_req(c, "GET", status + id));
        if (!s.ok() || !fld::Json::parse(s.body, st)) {
          err = error_message(s);
          return false;
        }
      }
      out = st;
      return true;
    }
    if (ev.status) ev.status(horde_wait_text(st));
    if (st.has("is_possible") && !st["is_possible"].as_bool()) {
      Http h;
      h.run(horde_req(c, "DELETE", status + id));
      err = horde_wait_text(st);
      return false;
    }
  }
}

Result horde_chat(const Job &job, const std::vector<PTurn> &turns, Http &http, const Events &ev) {
  Result res;
  for (auto &t : turns)
    for (auto &p : t.parts)
      if (p.t != Part::Text) {
        res.error = _("The AI Horde takes text only.");
        return res;
      }
  int reply = job.params.max_tokens > 0 ? std::min(job.params.max_tokens, 512) : 300;
  Prompt p = prepared_prompt(job.prompt, turns);
  trim_prompt(p, job.params.context > 0 ? job.params.context : 4096, reply);
  std::vector<std::string> stop;
  std::string raw = to_raw(p, find_template(job.cfg.template_id), job.task, stop);
  fld::Json st;
  if (ev.status) ev.status(_("Sending to the AI Horde…"));
  if (!horde_run(job.cfg, http, ev, "/generate/text/async", "/generate/text/status/", "/generate/text/status/",
                 horde_text_body(raw, job.params, stop, job.model), st, res.error))
    return res;
  for (auto &g : st["generations"].items()) {
    res.text = g["text"].as_string();
    break;
  }
  if (job.task != Task::Continue) {
    size_t i = res.text.find_first_not_of(" \t\n");
    res.text = i == std::string::npos ? "" : res.text.substr(i);
  }
  // the Horde does not cut at the stop sequences
  for (auto &s : stop) {
    size_t at = res.text.find(s);
    if (at != std::string::npos) res.text.resize(at);
  }
  while (!res.text.empty() && isspace((unsigned char)res.text.back())) res.text.pop_back();
  if (ev.text) ev.text(res.text);
  res.ok = true;
  return res;
}

Result horde_image(const Job &job, Http &http, const Events &ev) {
  Result res;
  std::string init;
  for (auto &a : job.inputs) {
    std::string data;
    if (a.kind == Kind::Image && fld::read_file(a.path, data, 10u << 20)) init = base64_encode(data);
  }
  fld::Json st;
  if (ev.status) ev.status(_("Sending to the AI Horde…"));
  if (!horde_run(job.cfg, http, ev, "/generate/async", "/generate/check/", "/generate/status/",
                 horde_image_body(job, init), st, res.error))
    return res;
  for (auto &g : st["generations"].items()) {
    std::string img = g["img"].as_string(), e;
    Attachment a;
    if (fld::starts_with(img, "https://")) {
      if (download_media(http, job.cfg, img, job.media_dir, "image", "image/webp", a, e))
        res.files.push_back(a);
      else
        res.error = e;
    } else {
      std::string bytes;
      if (base64_decode(img, bytes)) {
        a = save_media(job.media_dir, "image", bytes, "image/webp");
        if (!a.path.empty()) res.files.push_back(a);
      }
    }
    if (g["censored"].as_bool()) res.note = _("The volunteer's filter blanked a picture.");
  }
  res.ok = !res.files.empty();
  if (!res.ok && res.error.empty()) res.error = _("No picture came back.");
  return res;
}

bool horde_models(const BackendConfig &c, Mode mode, Http &http, std::vector<std::string> &models, std::string &err) {
  HttpRequest r = horde_req(c, "GET", mode == Mode::Image ? "/status/models?type=image" : "/status/models?type=text");
  HttpResponse resp = http.run(r);
  fld::Json j;
  if (!resp.ok() || !fld::Json::parse(resp.body, j) || !j.is_array()) {
    err = resp.ok() ? _("the list of models could not be read") : error_message(resp);
    return false;
  }
  // the ones most volunteers run first
  std::vector<std::pair<int, std::string>> list;
  for (auto &m : j.items())
    if (m["name"].is_string()) list.push_back({-(int)m["count"].as_int(0, 0, 2147483647), m["name"].as_string()});
  std::sort(list.begin(), list.end());
  for (auto &m : list) models.push_back(m.second);
  if (models.empty()) err = _("no volunteers are online");
  return !models.empty();
}

} // namespace aichat
