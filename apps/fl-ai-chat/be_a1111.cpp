// Automatic1111's and Forge's API (KoboldCpp makes pictures through the same)
#include "fld/i18n.h"
#include <algorithm>
#include <atomic>
#include <thread>
#include <unistd.h>

#include "backend.h"
#include "codec.h"
#include "fld/util.h"

namespace aichat {

fld::Json a1111_body(const Job &job, const std::string &init_b64) {
  const Params &p = job.params;
  fld::Json b = fld::Json::object();
  b.set("prompt", job.text);
  if (!p.negative.empty()) b.set("negative_prompt", p.negative);
  b.set("width", p.width > 0 ? p.width : 512);
  b.set("height", p.height > 0 ? p.height : 512);
  b.set("steps", p.steps > 0 ? p.steps : 20);
  b.set("cfg_scale", p.cfg > 0 ? p.cfg : 7.0);
  if (!p.sampler.empty()) b.set("sampler_name", p.sampler);
  b.set("seed", (double)p.seed);
  b.set("batch_size", p.count > 0 ? p.count : 1);
  b.set("n_iter", 1);
  if (!init_b64.empty()) {
    b.set("init_images", fld::Json::array().push(init_b64));
    b.set("denoising_strength", p.denoise);
  }
  if (job.cfg.type == Type::A1111 && !job.model.empty())
    b.set("override_settings", fld::Json::object().set("sd_model_checkpoint", job.model));
  return b;
}

Result a1111_image(const Job &job, Http &http, const Events &ev) {
  Result res;
  const BackendConfig &c = job.cfg;
  std::string init;
  for (auto &a : job.inputs) {
    std::string data;
    if (a.kind == Kind::Image && fld::read_file(a.path, data, 30u << 20)) init = base64_encode(data);
  }
  HttpRequest r;
  r.method = "POST";
  r.url = join_url(c.url, init.empty() ? "/sdapi/v1/txt2img" : "/sdapi/v1/img2img");
  r.local = c.local;
  r.headers = auth_headers(c);
  r.headers.push_back("Content-Type: application/json");
  r.body = a1111_body(job, init).dump();
  if (ev.status) ev.status(_("Drawing…"));

  // how far it got, asked while the picture is drawn
  std::atomic<bool> done{false};
  std::thread progress([&] {
    Http ph;
    while (!done) {
      for (int i = 0; i < 15 && !done; i++) usleep(100000);
      if (done) break;
      HttpRequest q;
      q.url = join_url(c.url, "/sdapi/v1/progress?skip_current_image=true");
      q.local = c.local;
      q.timeout = 10;
      q.headers = auth_headers(c);
      HttpResponse pr = ph.run(q);
      fld::Json j;
      if (pr.ok() && fld::Json::parse(pr.body, j) && j["progress"].as_number() > 0 && ev.status && !done)
        ev.status(fld::format(_("Drawing… %s%%"), {std::to_string((int)std::min(100.0, j["progress"].as_number() * 100))}));
    }
  });
  HttpResponse resp = http.run(r);
  done = true;
  progress.join();
  if (resp.cancelled) {
    Http ih;
    HttpRequest q;
    q.method = "POST";
    q.url = join_url(c.url, "/sdapi/v1/interrupt");
    q.local = c.local;
    q.timeout = 10;
    q.headers = auth_headers(c);
    ih.run(q);
    res.error = _("Stopped.");
    return res;
  }
  if (!resp.ok()) {
    res.error = error_message(resp);
    return res;
  }
  fld::Json j;
  if (!fld::Json::parse(resp.body, j)) {
    res.error = _("The reply could not be read.");
    return res;
  }
  for (auto &im : j["images"].items()) {
    std::string bytes;
    if (!im.is_string() || !base64_decode(im.as_string(), bytes) || bytes.empty()) continue;
    Attachment a = save_media(job.media_dir, "image", bytes, "image/png");
    if (!a.path.empty()) res.files.push_back(a);
  }
  res.ok = !res.files.empty();
  if (!res.ok) res.error = _("No picture came back.");
  return res;
}

bool a1111_models(const BackendConfig &c, Http &http, std::vector<std::string> &models, std::string &err) {
  HttpRequest r;
  r.url = join_url(c.url, "/sdapi/v1/sd-models");
  r.local = c.local;
  r.timeout = 20;
  r.headers = auth_headers(c);
  HttpResponse resp = http.run(r);
  fld::Json j;
  if (!resp.ok() || !fld::Json::parse(resp.body, j) || !j.is_array()) {
    err = resp.ok() ? _("the list of models could not be read") : error_message(resp);
    return false;
  }
  for (auto &m : j.items())
    if (m["title"].is_string()) models.push_back(m["title"].as_string());
  if (models.empty()) err = _("no models are installed");
  return !models.empty();
}

} // namespace aichat
