// fl-ai-chat: character cards (the Character Card V1, V2 and V3 formats), as
// JSON or inside a PNG's tEXt chunks ("chara": V2 in base64, "ccv3": V3)
#pragma once
#include <string>
#include <vector>

#include "fld/json.h"

namespace aichat {

struct LoreEntry {
  std::vector<std::string> keys, secondary_keys;
  std::string content, comment;
  bool enabled = true, constant = false, selective = false, case_sensitive = false;
  int order = 100; // insertion_order: higher comes later (closer to the chat)
  fld::Json raw;   // the entry as read, so fields we do not edit survive
};

struct Card {
  std::string name, description, personality, scenario, first_mes, mes_example;
  std::string system_prompt, post_history_instructions, creator_notes, creator, character_version;
  std::vector<std::string> alternate_greetings, tags;
  std::string book_name;
  int scan_depth = 0, token_budget = 0; // 0: the defaults (4 messages, 512 tokens)
  std::vector<LoreEntry> book;
  fld::Json raw; // the card's "data" object as read
};

// From a PNG with a card in it or from JSON; false (and err) otherwise
bool read_card(const std::string &bytes, Card &card, std::string &err);
bool parse_card_json(const std::string &json, Card &card, std::string &err);
// The card as V2 JSON (v3: as V3, which keeps the same fields)
std::string card_to_json(const Card &card, bool v3 = false);
// The PNG image with the card written in it (V2 "chara" and V3 "ccv3"
// chunks); "" when png is not a PNG
std::string card_to_png(const std::string &png, const Card &card);

} // namespace aichat
