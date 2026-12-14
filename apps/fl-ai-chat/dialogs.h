// fl-ai-chat: its windows besides the main one
#pragma once
#include <string>

#include "card.h"
#include "store.h"

namespace aichat {

// A text to edit (a message); false when cancelled
bool edit_text_dialog(const std::string &title, std::string &text);
// The services: add, change, remove, test. Saves the settings and keys.
void services_dialog(Settings &s, const std::string &select);
// The chat's settings and the persona; true when something changed
bool chat_settings_dialog(Chat &c, const BackendConfig *b, Settings &s);
// A character card; png: its picture ("": none). True when saved.
bool card_dialog(Card &card, std::string &png, bool is_new);
// A picture file as PNG bytes, at most 1024 pixels high ("" when it cannot be read)
std::string picture_png(const std::string &path);

} // namespace aichat
