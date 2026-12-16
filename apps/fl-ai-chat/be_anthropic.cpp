// Claude, through Anthropic's Messages API
#include "fld/i18n.h"
#include "backend.h"
#include "fld/util.h"

namespace aichat {

const char *const kAnthropicVersion = "2026-10-21";

static bool one_of(const std::string &model, std::initializer_list<const char *> prefixes, bool exact) {
  for (auto p : prefixes) {
    std::string s = p;
    if (model == s || (!exact && fld::starts_with(model, s + "-"))) return true;
  }
  return false;
}

bool claude_modern(const std::string &model) {
  return one_of(model,
                {"claude-opus-5", "claude-sonnet-5", "claude-haiku-5", "claude-fable-5", "claude-mythos-5",
                 "claude-opus-4-6", "claude-opus-4-7", "claude-opus-4-8", "claude-sonnet-4-6"},
                false);
}

bool claude_fallbacks(const std::string &model) {
  return one_of(
      model, {"claude-fable-5-1", "claude-fable-5-2", "claude-opus-5-5", "claude-opus-5", "claude-sonnet-5-5"}, true);
}

static std::vector<std::string> beta_headers(const std::string &model) {
  std::vector<std::string> b;
  if (claude_modern(model)) b.push_back("thinking-binding-controls-2026-08-01");
  if (claude_fallbacks(model)) b.push_back("server-side-fallback-2026-07-01");
  return b;
}

fld::Json anthropic_body(const std::string &model, const Params &p, const std::string &system,
                         const std::vector<PTurn> &turns_in, const std::string &after) {
  std::vector<PTurn> turns = turns_in;
  append_after(turns, after);
  // the conversation starts with the user and ends with the user: Claude
  // cannot be given the start of its reply
  if (turns.empty() || turns.front().role != "user") {
    PTurn t;
    t.role = "user";
    t.parts.push_back({Part::Text, "[The chat begins.]", "", "", ""});
    turns.insert(turns.begin(), t);
  }
  if (turns.back().role != "user") {
    PTurn t;
    t.role = "user";
    t.parts.push_back({Part::Text, "[Go on.]", "", "", ""});
    turns.push_back(t);
  }
  fld::Json msgs = fld::Json::array();
  for (auto &t : turns) {
    fld::Json content = fld::Json::array();
    const Message *m = t.source;
    // Claude's own reply goes back exactly as it came, thinking and all,
    // while it is the version shown and was not edited
    fld::Json replay;
    if (t.role == "assistant" && m && !m->blocks.empty() && m->blocks_model == model &&
        m->blocks_version == m->current && fld::Json::parse(m->blocks, replay) && replay.is_array() &&
        !replay.items().empty()) {
      msgs.push(fld::Json::object().set("role", "assistant").set("content", replay));
      continue;
    }
    for (auto &part : t.parts) {
      fld::Json c = fld::Json::object();
      switch (part.t) {
      case Part::Text:
        if (part.text.empty()) continue;
        c.set("type", "text").set("text", part.text);
        break;
      case Part::Image:
        c.set("type", "image")
            .set("source",
                 fld::Json::object().set("type", "base64").set("media_type", part.mime).set("data", part.data));
        break;
      case Part::Pdf:
        c.set("type", "document")
            .set("source",
                 fld::Json::object().set("type", "base64").set("media_type", "application/pdf").set("data", part.data))
            .set("title", part.name);
        break;
      case Part::Audio: continue; // Claude does not take sound
      }
      content.push(c);
    }
    if (content.items().empty()) content.push(fld::Json::object().set("type", "text").set("text", "…"));
    msgs.push(fld::Json::object().set("role", t.role).set("content", content));
  }
  fld::Json b = fld::Json::object();
  b.set("model", model);
  bool modern = claude_modern(model);
  b.set("max_tokens", p.max_tokens > 0 ? p.max_tokens : (modern ? 64000 : 8192));
  b.set("stream", true);
  if (!system.empty()) b.set("system", system);
  b.set("messages", msgs);
  if (modern) {
    // the reasoning is shown in summary; editing or deleting earlier
    // messages drops the thinking that no longer fits instead of failing
    b.set("thinking", fld::Json::object()
                          .set("type", "adaptive")
                          .set("display", "summarized")
                          .set("block_binding", fld::Json::object().set("prefix_mismatch_behavior", "drop_block")));
    if (!p.effort.empty()) b.set("output_config", fld::Json::object().set("effort", p.effort));
  }
  if (claude_fallbacks(model)) b.set("fallbacks", "default");
  return b;
}

void ClaudeStream::event(const std::string &type, const std::string &data, std::string &text, std::string &thinking) {
  fld::Json j;
  if (!fld::Json::parse(data, j) || !j.is_object()) return;
  std::string t = j["type"].is_string() ? j["type"].as_string() : type;
  size_t idx = (size_t)j["index"].as_int(0, 0, 2147483647);
  if (t == "content_block_start") {
    if (open.size() <= idx) open.resize(idx + 1);
    Block &b = open[idx];
    b.start = j["content_block"];
    b.used = true;
    if (b.start["type"].as_string() == "text") b.text = b.start["text"].as_string();
    if (b.start["type"].as_string() == "thinking") b.thinking = b.start["thinking"].as_string();
    text += b.text;
    thinking += b.thinking;
  } else if (t == "content_block_delta") {
    if (idx >= open.size()) return;
    Block &b = open[idx];
    const fld::Json &d = j["delta"];
    std::string dt = d["type"].as_string();
    if (dt == "text_delta") {
      b.text += d["text"].as_string();
      text += d["text"].as_string();
    } else if (dt == "thinking_delta") {
      b.thinking += d["thinking"].as_string();
      thinking += d["thinking"].as_string();
    } else if (dt == "signature_delta") {
      b.signature += d["signature"].as_string();
    } else if (dt == "citations_delta") {
      b.citations.push(d["citation"]);
    }
  } else if (t == "message_delta") {
    if (j["delta"]["stop_reason"].is_string()) stop_reason = j["delta"]["stop_reason"].as_string();
  } else if (t == "error") {
    const fld::Json &e = j["error"];
    error = e["message"].is_string() ? e["message"].as_string() : _("Claude reported an error.");
  }
}

std::string ClaudeStream::blocks_json() const {
  fld::Json out = fld::Json::array();
  for (auto &b : open) {
    if (!b.used) continue;
    fld::Json block = b.start;
    std::string type = block["type"].as_string();
    if (type == "text") {
      block.set("text", b.text);
      if (!b.citations.items().empty()) block.set("citations", b.citations);
    } else if (type == "thinking") {
      block.set("thinking", b.thinking);
      block.set("signature", b.signature);
    }
    out.push(block);
  }
  return out.dump();
}

Result anthropic_chat(const Job &job, const std::vector<PTurn> &turns, Http &http, const Events &ev) {
  Result res;
  if (job.model.empty()) {
    res.error = _("Choose a model first.");
    return res;
  }
  HttpRequest r;
  r.method = "POST";
  r.url = join_url(job.cfg.url, "/messages");
  r.stream = true;
  r.local = job.cfg.local;
  r.headers = auth_headers(job.cfg);
  r.headers.push_back("Content-Type: application/json");
  std::vector<std::string> betas = beta_headers(job.model);
  if (!betas.empty()) r.headers.push_back("anthropic-beta: " + fld::join(betas, ","));
  r.body = anthropic_body(job.model, job.params, job.prompt.system, turns, job.prompt.after).dump();
  SseParser sse;
  ClaudeStream cs;
  auto handle = [&]() {
    std::string t, th;
    cs.event(sse.event, sse.data, t, th);
    if (!th.empty()) {
      res.reasoning += th;
      if (ev.reasoning) ev.reasoning(th);
    }
    if (!t.empty()) {
      res.text += t;
      if (ev.text) ev.text(t);
    }
  };
  if (ev.status) ev.status(fld::format(_("Waiting for %s…"), {job.cfg.name}));
  HttpResponse resp = http.run(r, [&](const std::string &line) {
    if (sse.feed(line)) handle();
  });
  if (sse.finish()) handle();
  if (!resp.cancelled && !resp.ok()) {
    res.error = error_message(resp);
    return res;
  }
  if (!cs.error.empty()) {
    res.error = cs.error;
    if (res.text.empty()) return res;
  }
  res.ok = true;
  // a reply that was cut short is not sent back as Claude's blocks
  if (!resp.cancelled && cs.error.empty()) res.blocks = cs.blocks_json();
  if (resp.cancelled)
    res.note = _("Stopped.");
  else if (cs.stop_reason == "max_tokens")
    res.note = _("The reply reached the length limit.");
  else if (cs.stop_reason == "refusal")
    res.note = _("Claude declined to answer this.");
  return res;
}

bool anthropic_models(const BackendConfig &c, Http &http, std::vector<std::string> &models, std::string &err) {
  std::string after;
  for (int page = 0; page < 5; page++) {
    HttpRequest r;
    r.url = join_url(c.url, "/models?limit=100") + (after.empty() ? "" : "&after_id=" + after);
    r.timeout = 30;
    r.headers = auth_headers(c);
    HttpResponse resp = http.run(r);
    fld::Json j;
    if (!resp.ok() || !fld::Json::parse(resp.body, j)) {
      err = resp.ok() ? _("the list of models could not be read") : error_message(resp);
      return false;
    }
    for (auto &m : j["data"].items())
      if (m["id"].is_string()) models.push_back(m["id"].as_string());
    if (!j["has_more"].as_bool() || !j["last_id"].is_string()) break;
    after = j["last_id"].as_string();
  }
  if (models.empty()) err = _("no models are listed");
  return !models.empty();
}

} // namespace aichat
