#include "fld/i18n.h"
#include "card.h"

#include "codec.h"

namespace aichat {

static std::string str(const fld::Json &j, const char *key) {
  const fld::Json &v = j[key];
  if (v.is_string()) return v.as_string();
  if (v.type() == fld::Json::Number) {
    char b[32];
    snprintf(b, sizeof b, "%g", v.as_number());
    return b;
  }
  return "";
}

static std::vector<std::string> strings(const fld::Json &j) {
  std::vector<std::string> out;
  if (j.is_array())
    for (auto &v : j.items())
      if (v.is_string()) out.push_back(v.as_string());
  return out;
}

static fld::Json json_strings(const std::vector<std::string> &v) {
  fld::Json a = fld::Json::array();
  for (auto &s : v) a.push(s);
  return a;
}

bool parse_card_json(const std::string &text, Card &card, std::string &err) {
  fld::Json root;
  if (!fld::Json::parse(text, root, &err) || !root.is_object()) {
    if (err.empty()) err = _("not a character card");
    return false;
  }
  // V2 and V3 keep the fields in "data"; V1 has them at the top
  const fld::Json &d = root["data"].is_object() ? root["data"] : root;
  card = Card();
  card.raw = d;
  card.name = str(d, "name");
  if (card.name.empty() && str(d, "first_mes").empty() && str(d, "description").empty()) {
    err = _("not a character card");
    return false;
  }
  card.description = str(d, "description");
  card.personality = str(d, "personality");
  card.scenario = str(d, "scenario");
  card.first_mes = str(d, "first_mes");
  card.mes_example = str(d, "mes_example");
  card.system_prompt = str(d, "system_prompt");
  card.post_history_instructions = str(d, "post_history_instructions");
  card.creator_notes = str(d, "creator_notes");
  card.creator = str(d, "creator");
  card.character_version = str(d, "character_version");
  card.alternate_greetings = strings(d["alternate_greetings"]);
  card.tags = strings(d["tags"]);
  const fld::Json &book = d["character_book"];
  if (book.is_object()) {
    card.book_name = str(book, "name");
    card.scan_depth = (int)book["scan_depth"].as_int();
    card.token_budget = (int)book["token_budget"].as_int();
    for (auto &e : book["entries"].items()) {
      if (!e.is_object()) continue;
      LoreEntry le;
      le.raw = e;
      le.keys = strings(e["keys"]);
      le.secondary_keys = strings(e["secondary_keys"]);
      le.content = str(e, "content");
      le.comment = str(e, "comment");
      if (le.comment.empty()) le.comment = str(e, "name");
      le.enabled = !e.has("enabled") || e["enabled"].as_bool();
      le.constant = e["constant"].as_bool();
      le.selective = e["selective"].as_bool();
      le.case_sensitive = e["case_sensitive"].as_bool();
      if (e["insertion_order"].type() == fld::Json::Number) le.order = (int)e["insertion_order"].as_int();
      card.book.push_back(le);
    }
  }
  return true;
}

bool read_card(const std::string &bytes, Card &card, std::string &err) {
  std::vector<std::pair<std::string, std::string>> chunks;
  if (png_chunks(bytes, chunks)) {
    std::string v2, v3;
    for (auto &t : png_text(bytes)) {
      if (t.first == "ccv3") v3 = t.second;
      if (t.first == "chara") v2 = t.second;
    }
    // V3 when there is one: it has everything V2 has
    for (const std::string *b : {&v3, &v2}) {
      if (b->empty()) continue;
      std::string json;
      if (base64_decode(*b, json) && parse_card_json(json, card, err)) return true;
    }
    err = _("this picture has no character card in it");
    return false;
  }
  return parse_card_json(bytes, card, err);
}

std::string card_to_json(const Card &c, bool v3) {
  fld::Json d = c.raw.is_object() ? c.raw : fld::Json::object();
  d.set("name", c.name);
  d.set("description", c.description);
  d.set("personality", c.personality);
  d.set("scenario", c.scenario);
  d.set("first_mes", c.first_mes);
  d.set("mes_example", c.mes_example);
  d.set("system_prompt", c.system_prompt);
  d.set("post_history_instructions", c.post_history_instructions);
  d.set("creator_notes", c.creator_notes);
  d.set("creator", c.creator);
  d.set("character_version", c.character_version);
  d.set("alternate_greetings", json_strings(c.alternate_greetings));
  d.set("tags", json_strings(c.tags));
  if (!d["extensions"].is_object()) d.set("extensions", fld::Json::object());
  if (v3 && !d["group_only_greetings"].is_array()) d.set("group_only_greetings", fld::Json::array());
  if (!c.book.empty() || d["character_book"].is_object()) {
    fld::Json book = d["character_book"].is_object() ? d["character_book"] : fld::Json::object();
    if (!c.book_name.empty()) book.set("name", c.book_name);
    if (c.scan_depth > 0) book.set("scan_depth", c.scan_depth);
    if (c.token_budget > 0) book.set("token_budget", c.token_budget);
    if (!book["extensions"].is_object()) book.set("extensions", fld::Json::object());
    fld::Json entries = fld::Json::array();
    int id = 0;
    for (auto &e : c.book) {
      fld::Json j = e.raw.is_object() ? e.raw : fld::Json::object();
      j.set("keys", json_strings(e.keys));
      j.set("secondary_keys", json_strings(e.secondary_keys));
      j.set("content", e.content);
      j.set("comment", e.comment);
      j.set("enabled", e.enabled);
      j.set("constant", e.constant);
      j.set("selective", e.selective);
      j.set("case_sensitive", e.case_sensitive);
      j.set("insertion_order", e.order);
      if (!j.has("id")) j.set("id", id);
      if (!j["extensions"].is_object()) j.set("extensions", fld::Json::object());
      if (v3 && !j.has("use_regex")) j.set("use_regex", false);
      entries.push(j);
      id++;
    }
    book.set("entries", entries);
    d.set("character_book", book);
  }
  fld::Json root = fld::Json::object();
  root.set("spec", v3 ? "chara_card_v3" : "chara_card_v2");
  root.set("spec_version", v3 ? "3.0" : "2.0");
  root.set("data", d);
  // V1 readers look at the top level
  if (!v3)
    for (const char *k : {"name", "description", "personality", "scenario", "first_mes", "mes_example"})
      root.set(k, d[k]);
  return root.dump();
}

std::string card_to_png(const std::string &png, const Card &card) {
  return png_set_text(
      png, {"chara", "ccv3"},
      {{"chara", base64_encode(card_to_json(card, false))}, {"ccv3", base64_encode(card_to_json(card, true))}});
}

} // namespace aichat
