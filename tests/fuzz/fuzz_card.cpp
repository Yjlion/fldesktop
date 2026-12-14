// Character cards as fl-ai-chat reads them: PNG chunks, base64 and card
// JSON (V1, V2, V3), then written back out and read again; the lorebook
// scan and prompt building run on whatever was read.
#include "card.h"
#include "codec.h"
#include "prompt.h"
#include <cstdint>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  std::string s(reinterpret_cast<const char *>(data), size);
  aichat::Card card;
  std::string err;
  if (!aichat::read_card(s, card, err)) return 0;
  aichat::Card again;
  aichat::parse_card_json(aichat::card_to_json(card, true), again, err);
  std::string png = aichat::card_to_png(s, card);
  if (!png.empty()) aichat::read_card(png, again, err);
  aichat::Chat chat;
  aichat::Message m;
  m.role = "user";
  m.text = "hello " + card.name;
  chat.messages.push_back(m);
  chat.character = "card";
  aichat::Persona me;
  aichat::Prompt p = aichat::build_prompt(chat, &card, me, aichat::Task::Reply, 2048, 256);
  std::vector<std::string> stop;
  aichat::to_raw(p, aichat::find_template("chatml"), aichat::Task::Reply, stop);
  return 0;
}
