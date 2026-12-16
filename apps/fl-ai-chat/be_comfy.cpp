// ComfyUI: a workflow (in ComfyUI's API format) with %placeholders% is
// filled in, queued, and its outputs fetched when it is done. Pictures and
// sound both come this way.
#include "fld/i18n.h"
#include <ctime>
#include <random>
#include <unistd.h>

#include "backend.h"
#include "codec.h"
#include "fld/util.h"

namespace aichat {

static bool number_placeholder(const std::string &s, const ComfyValues &v, double &n) {
  if (s == "%seed%")
    n = (double)v.seed;
  else if (s == "%width%")
    n = v.width;
  else if (s == "%height%")
    n = v.height;
  else if (s == "%steps%")
    n = v.steps;
  else if (s == "%cfg%")
    n = v.cfg;
  else if (s == "%seconds%")
    n = v.seconds;
  else if (s == "%denoise%")
    n = v.denoise;
  else if (s == "%count%")
    n = 1;
  else
    return false;
  return true;
}

fld::Json comfy_fill(const fld::Json &w, const ComfyValues &v) {
  switch (w.type()) {
  case fld::Json::String: {
    double n;
    if (number_placeholder(w.as_string(), v, n)) return fld::Json(n);
    std::string s = w.as_string();
    if (s.find('%') == std::string::npos) return w;
    s = replace_all(s, "%prompt%", v.prompt);
    s = replace_all(s, "%negative%", v.negative);
    s = replace_all(s, "%model%", v.model);
    s = replace_all(s, "%image%", v.image);
    return fld::Json(s);
  }
  case fld::Json::Array: {
    fld::Json a = fld::Json::array();
    for (auto &x : w.items()) a.push(comfy_fill(x, v));
    return a;
  }
  case fld::Json::Object: {
    fld::Json o = fld::Json::object();
    for (auto &m : w.members()) o.set(m.first, comfy_fill(m.second, v));
    return o;
  }
  default: return w;
  }
}

std::vector<ComfyOutput> comfy_outputs(const fld::Json &entry) {
  std::vector<ComfyOutput> saved, temp;
  for (auto &node : entry["outputs"].members())
    for (const char *key : {"images", "audio", "gifs", "videos"})
      for (auto &f : node.second[key].items()) {
        if (!f["filename"].is_string()) continue;
        ComfyOutput o{f["filename"].as_string(), f["subfolder"].as_string(), f["type"].as_string()};
        (o.type == "output" ? saved : temp).push_back(o);
      }
  // previews only when nothing was saved
  return saved.empty() ? temp : saved;
}

static bool uses(const fld::Json &w, const std::string &placeholder) {
  return w.dump().find(placeholder) != std::string::npos;
}

static HttpRequest comfy_req(const BackendConfig &c, const std::string &method, const std::string &path) {
  HttpRequest r;
  r.method = method;
  r.url = join_url(c.url, path);
  r.local = c.local;
  r.timeout = 60;
  r.headers = auth_headers(c);
  if (method == "POST") r.headers.push_back("Content-Type: application/json");
  return r;
}

Result comfy_generate(const Job &job, Http &http, const Events &ev) {
  Result res;
  const BackendConfig &c = job.cfg;
  bool audio = job.mode == Mode::Audio;
  const Attachment *init = nullptr;
  for (auto &a : job.inputs)
    if (a.kind == Kind::Image) init = &a;
  std::string file = audio ? c.comfy_audio : c.comfy_image;
  if (file.empty())
    file = job.data_dir + "/ai-chat/workflows/" + (audio ? "audio.json" : init ? "img2img.json" : "txt2img.json");
  std::string text;
  fld::Json w;
  if (!fld::read_file(file, text) || !fld::Json::parse(text, w) || !w.is_object()) {
    res.error = fld::format(_("The ComfyUI workflow %s could not be read. Save it with “Export (API)”."), {fld::tilde(file)});
    return res;
  }
  if (uses(w, "%model%") && job.model.empty()) {
    res.error = _("Choose a model first.");
    return res;
  }
  ComfyValues v;
  const Params &p = job.params;
  v.prompt = job.text;
  v.negative = p.negative;
  v.model = job.model;
  static std::mt19937_64 rng(std::random_device{}());
  v.seed = p.seed >= 0 ? p.seed : (long long)(rng() % 1000000000000ull);
  if (p.width > 0) v.width = p.width;
  if (p.height > 0) v.height = p.height;
  v.steps = p.steps > 0 ? p.steps : (audio ? 50 : 20);
  v.cfg = p.cfg > 0 ? p.cfg : (audio ? 5 : 7);
  v.seconds = p.seconds > 0 ? p.seconds : 30;
  v.denoise = p.denoise;

  if (init && uses(w, "%image%")) {
    if (ev.status) ev.status(_("Sending the picture…"));
    HttpRequest u = comfy_req(c, "POST", "/upload/image");
    u.headers = auth_headers(c);
    u.form = {{"image", "@" + init->path + ";type=" + init->mime}, {"overwrite", "true"}};
    HttpResponse ur = http.run(u);
    fld::Json uj;
    if (!ur.ok() || !fld::Json::parse(ur.body, uj) || !uj["name"].is_string()) {
      res.error = ur.ok() ? _("The picture could not be sent.") : error_message(ur);
      return res;
    }
    v.image = uj["subfolder"].as_string().empty() ? uj["name"].as_string()
                                                  : uj["subfolder"].as_string() + "/" + uj["name"].as_string();
  }

  HttpRequest r = comfy_req(c, "POST", "/prompt");
  r.body = fld::Json::object().set("prompt", comfy_fill(w, v)).set("client_id", "fl-ai-chat").dump();
  if (ev.status) ev.status(_("Queued in ComfyUI…"));
  HttpResponse resp = http.run(r);
  fld::Json j;
  if (!resp.ok() || !fld::Json::parse(resp.body, j) || !j["prompt_id"].is_string()) {
    res.error = error_message(resp);
    if (resp.ok()) res.error = _("ComfyUI did not take the workflow.");
    return res;
  }
  std::string id = j["prompt_id"].as_string();
  time_t start = time(nullptr);
  fld::Json entry;
  for (;;) {
    nap(http, 1.0);
    if (http.cancelled()) {
      Http h;
      HttpRequest d = comfy_req(c, "POST", "/queue");
      d.body = fld::Json::object().set("delete", fld::Json::array().push(id)).dump();
      h.run(d);
      h.run(comfy_req(c, "POST", "/interrupt"));
      res.error = _("Stopped.");
      return res;
    }
    HttpResponse h = http.run(comfy_req(c, "GET", "/history/" + id));
    fld::Json hj;
    if (!h.ok() || !fld::Json::parse(h.body, hj)) {
      if (h.cancelled) continue;
      res.error = error_message(h);
      return res;
    }
    if (hj[id].is_object()) {
      entry = hj[id];
      const fld::Json &st = entry["status"];
      if (st["status_str"].as_string() == "error") {
        res.error = _("The workflow failed in ComfyUI.");
        for (auto &m : st["messages"].items())
          if (m.is_array() && m.items().size() > 1 && m.items()[0].as_string() == "execution_error") {
            const fld::Json &d = m.items()[1];
            res.error += " " + d["node_type"].as_string() + ": " + d["exception_message"].as_string();
          }
        return res;
      }
      if (st["completed"].as_bool() || !entry["outputs"].members().empty()) break;
    }
    if (ev.status)
      ev.status(fld::format(audio ? _("Making the sound… %s s") : _("Drawing… %s s"),
                            {std::to_string((int)(time(nullptr) - start))}));
  }
  for (auto &o : comfy_outputs(entry)) {
    std::string url = join_url(c.url, "/view?filename=" + url_encode(o.filename) +
                                          "&subfolder=" + url_encode(o.subfolder) + "&type=" + url_encode(o.type));
    Attachment a;
    std::string e;
    std::string hint = mime_for(o.filename);
    if (download_media(http, c, url, job.media_dir, audio ? "audio" : "image", hint, a, e))
      res.files.push_back(a);
    else
      res.error = e;
  }
  res.ok = !res.files.empty();
  if (!res.ok && res.error.empty()) res.error = _("The workflow saved no files.");
  return res;
}

bool comfy_models(const BackendConfig &c, Http &http, std::vector<std::string> &models, std::string &err) {
  HttpResponse resp = http.run(comfy_req(c, "GET", "/models/checkpoints"));
  fld::Json j;
  if (resp.ok() && fld::Json::parse(resp.body, j) && j.is_array()) {
    for (auto &m : j.items())
      if (m.is_string()) models.push_back(m.as_string());
  } else {
    // older ComfyUI: the checkpoint loader's choices
    resp = http.run(comfy_req(c, "GET", "/object_info/CheckpointLoaderSimple"));
    if (!resp.ok() || !fld::Json::parse(resp.body, j)) {
      err = error_message(resp);
      return false;
    }
    const fld::Json &names = j["CheckpointLoaderSimple"]["input"]["required"]["ckpt_name"];
    if (names.is_array() && !names.items().empty())
      for (auto &m : names.items()[0].items())
        if (m.is_string()) models.push_back(m.as_string());
  }
  if (models.empty()) err = _("ComfyUI has no checkpoints");
  return !models.empty();
}

} // namespace aichat
