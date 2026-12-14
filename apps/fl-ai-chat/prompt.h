// fl-ai-chat: what is sent to a model. A chat (and in character mode the
// card, the persona and the lorebook) becomes a system prompt and turns, for
// chat services, or one text in an instruct template, for text completion
// services (KoboldCpp, AI Horde).
#pragma once
#include <string>
#include <vector>

#include "card.h"
#include "types.h"

namespace aichat {

struct Template {
  std::string id, label;
  std::string sys_pre, sys_suf, user_pre, user_suf, asst_pre, asst_suf;
  std::vector<std::string> stop;
  bool names = false; // always "Name: " before each message (the plain template)
};
const std::vector<Template> &templates();
// The template with this id; the first (ChatML) when there is none
const Template &find_template(const std::string &id);

struct Persona {
  std::string name, description; // name "": "User"
  std::string picture;           // a picture file shown beside your messages ("": your initial)
};

enum class Task {
  Reply,       // the next reply of the assistant or character
  Continue,    // more of the last reply
  Impersonate, // the user's next message, written for them
};

struct Turn {
  std::string role; // "user" or "assistant"
  std::string name, text;
  std::vector<Attachment> files;
  const Message *source = nullptr; // the chat's message (nullptr: an instruction)
};

struct Prompt {
  std::string system;
  std::vector<Turn> turns;
  std::string after; // the card's post-history instructions
  std::string char_name, user_name;
  bool character = false;
  int dropped = 0; // old messages left out to fit the context
};

std::string macros(const std::string &text, const std::string &chr, const std::string &user);
// The system prompt used when a card has none (with {{char}}/{{user}})
extern const char *const kDefaultCharacterSystem;

int estimate_tokens(const std::string &text);
// Lorebook entries that apply: constant ones and those whose keys appear in
// the recent texts, in insertion order, within the book's token budget
std::vector<const LoreEntry *> lore_matches(const Card &card, const std::vector<std::string> &recent);

// context_tokens: the most to send (0: everything); reserve: room kept for the reply
Prompt build_prompt(const Chat &chat, const Card *card, const Persona &persona, Task task, int context_tokens,
                    int reserve);
// Adds a note (the Author's Note, a card's depth prompt) to the user's
// message `depth` messages from the end (0: the last one)
void insert_note(std::vector<Turn> &turns, const std::string &note, int depth);
// A reply made clean: cut where the model starts writing the user's part
// ("\nUser:"), and with trim, after its last finished sentence
std::string clean_reply(const std::string &text, const std::string &user_name, bool trim);
// Leaves out the oldest turns until the prompt fits in context_tokens
void trim_prompt(Prompt &p, int context_tokens, int reserve);
// The prompt as one text for a text completion model; stop gets the
// sequences that end the reply
std::string to_raw(const Prompt &p, const Template &t, Task task, std::vector<std::string> &stop);

} // namespace aichat
