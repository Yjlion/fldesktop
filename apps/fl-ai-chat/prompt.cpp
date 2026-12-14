#include "prompt.h"

#include <algorithm>
#include <cctype>
#include <ctime>

#include "codec.h"
#include "fld/util.h"

namespace aichat {

const char *const kDefaultCharacterSystem =
    "Write {{char}}'s next reply in a fictional chat between {{char}} and {{user}}. Stay in character, "
    "keep to the scenario, and write only for {{char}}: never write {{user}}'s words or actions.";

const std::vector<Template> &templates() {
  static const std::vector<Template> t = {
      {"chatml",
       "ChatML",
       "<|im_start|>system\n",
       "<|im_end|>\n",
       "<|im_start|>user\n",
       "<|im_end|>\n",
       "<|im_start|>assistant\n",
       "<|im_end|>\n",
       {"<|im_end|>", "<|im_start|>"},
       false},
      {"llama3",
       "Llama 3",
       "<|start_header_id|>system<|end_header_id|>\n\n",
       "<|eot_id|>",
       "<|start_header_id|>user<|end_header_id|>\n\n",
       "<|eot_id|>",
       "<|start_header_id|>assistant<|end_header_id|>\n\n",
       "<|eot_id|>",
       {"<|eot_id|>", "<|start_header_id|>"},
       false},
      {"mistral", "Mistral", "[INST] ", " [/INST]\n", "[INST] ", " [/INST]", "", "</s>", {"</s>", "[INST]"}, false},
      {"gemma",
       "Gemma",
       "<start_of_turn>user\n",
       "<end_of_turn>\n",
       "<start_of_turn>user\n",
       "<end_of_turn>\n",
       "<start_of_turn>model\n",
       "<end_of_turn>\n",
       {"<end_of_turn>", "<start_of_turn>"},
       false},
      {"alpaca",
       "Alpaca",
       "",
       "\n\n",
       "### Instruction:\n",
       "\n\n",
       "### Response:\n",
       "\n\n",
       {"### Instruction:", "### Response:"},
       false},
      {"vicuna", "Vicuna", "", "\n\n", "USER: ", "\n", "ASSISTANT: ", "</s>\n", {"USER:", "</s>"}, false},
      {"metharme",
       "Metharme (Pygmalion)",
       "<|system|>",
       "",
       "<|user|>",
       "",
       "<|model|>",
       "",
       {"<|user|>", "<|system|>"},
       false},
      {"plain", "Plain text (Name: message)", "", "\n\n", "", "\n", "", "\n", {}, true},
  };
  return t;
}

const Template &find_template(const std::string &id) {
  for (auto &t : templates())
    if (t.id == id) return t;
  return templates().front();
}

static std::string replace_nocase(const std::string &s, const std::string &from, const std::string &to) {
  std::string low = fld::lower(s), f = fld::lower(from), out;
  size_t at = 0, hit;
  while ((hit = low.find(f, at)) != std::string::npos) {
    out += s.substr(at, hit - at) + to;
    at = hit + f.size();
  }
  return out + s.substr(at);
}

std::string macros(const std::string &text, const std::string &chr, const std::string &user) {
  if (text.find('{') == std::string::npos && text.find('<') == std::string::npos) return text;
  std::string s = replace_nocase(text, "{{char}}", chr);
  s = replace_nocase(s, "{{user}}", user);
  s = replace_all(s, "<BOT>", chr);
  s = replace_all(s, "<USER>", user);
  if (s.find("{{") != std::string::npos) {
    time_t t = time(nullptr);
    s = replace_nocase(s, "{{date}}", fld::format_time(t, "%Y-%m-%d"));
    s = replace_nocase(s, "{{time}}", fld::format_time(t, "%H:%M"));
  }
  return s;
}

int estimate_tokens(const std::string &text) { return (int)(text.size() + 3) / 4; }

static bool key_in(const std::string &key, const std::string &text, bool case_sensitive) {
  std::string k = fld::trim(key);
  if (k.empty()) return false;
  return case_sensitive ? text.find(k) != std::string::npos : contains_nocase(text, k);
}

std::vector<const LoreEntry *> lore_matches(const Card &card, const std::vector<std::string> &recent) {
  std::string text;
  for (auto &r : recent) text += r + "\n";
  std::vector<const LoreEntry *> hits;
  for (auto &e : card.book) {
    if (!e.enabled || e.content.empty()) continue;
    bool hit = e.constant;
    for (auto &k : e.keys) hit = hit || key_in(k, text, e.case_sensitive);
    if (hit && !e.constant && e.selective && !e.secondary_keys.empty()) {
      bool second = false;
      for (auto &k : e.secondary_keys) second = second || key_in(k, text, e.case_sensitive);
      hit = second;
    }
    if (hit) hits.push_back(&e);
  }
  std::stable_sort(hits.begin(), hits.end(),
                   [](const LoreEntry *a, const LoreEntry *b) { return a->order < b->order; });
  int budget = card.token_budget > 0 ? card.token_budget : 512, used = 0;
  std::vector<const LoreEntry *> out;
  for (auto *e : hits) {
    int n = estimate_tokens(e->content);
    if (used + n > budget && !e->constant) continue;
    used += n;
    out.push_back(e);
  }
  return out;
}

static void add_part(std::string &sys, const std::string &part) {
  std::string p = fld::trim(part);
  if (p.empty()) return;
  if (!sys.empty()) sys += "\n\n";
  sys += p;
}

static int turn_tokens(const Turn &t) {
  int n = estimate_tokens(t.text) + 4;
  for (auto &f : t.files) n += f.kind == Kind::Image ? 800 : 200;
  return n;
}

Prompt build_prompt(const Chat &chat, const Card *card, const Persona &persona, Task task, int context_tokens,
                    int reserve) {
  Prompt p;
  p.character = card != nullptr;
  p.user_name = persona.name.empty() ? "User" : persona.name;
  p.char_name = card ? (card->name.empty() ? "Character" : card->name) : "Assistant";
  const std::string &C = p.char_name, &U = p.user_name;

  std::vector<Turn> turns;
  for (auto &m : chat.messages) {
    if (m.error || (m.role != "user" && m.role != "assistant")) continue;
    if (m.text.empty() && m.files.empty()) continue;
    Turn t;
    t.role = m.role;
    t.name = !m.name.empty() ? m.name : (m.role == "user" ? U : C);
    t.text = m.text;
    t.files = m.files;
    t.source = &m;
    turns.push_back(t);
  }

  if (card) {
    std::string sys = card->system_prompt.empty()
                          ? std::string(kDefaultCharacterSystem)
                          : replace_all(card->system_prompt, "{{original}}", kDefaultCharacterSystem);
    std::string s = macros(sys, C, U);
    add_part(s, macros(card->description, C, U));
    if (!fld::trim(card->personality).empty()) add_part(s, C + "'s personality: " + macros(card->personality, C, U));
    if (!fld::trim(card->scenario).empty()) add_part(s, "Scenario: " + macros(card->scenario, C, U));
    if (!fld::trim(persona.description).empty()) add_part(s, "About " + U + ": " + macros(persona.description, C, U));
    // the lorebook looks at the last few messages
    int depth = card->scan_depth > 0 ? card->scan_depth : 4;
    std::vector<std::string> recent;
    for (int i = (int)turns.size() - 1; i >= 0 && (int)recent.size() < depth; i--) recent.push_back(turns[i].text);
    std::string lore;
    for (auto *e : lore_matches(*card, recent)) add_part(lore, macros(e->content, C, U));
    add_part(s, lore);
    std::string ex = macros(card->mes_example, C, U);
    ex = replace_all(ex, "<START>\n", "");
    ex = replace_all(ex, "<START>", "");
    if (!fld::trim(ex).empty()) add_part(s, "Examples of how " + C + " writes:\n" + fld::trim(ex));
    add_part(s, macros(chat.memory, C, U));
    p.system = s;
    p.after = macros(card->post_history_instructions, C, U);
    // the card's own note for the end of the chat (SillyTavern's depth prompt)
    const fld::Json &dp = card->raw["extensions"]["depth_prompt"];
    if (dp.is_object() && !fld::trim(dp["prompt"].as_string()).empty())
      insert_note(turns, macros(dp["prompt"].as_string(), C, U),
                  dp.has("depth") ? std::max(0, (int)dp["depth"].as_number()) : 4);
  } else {
    p.system = macros(chat.system, C, U);
    add_part(p.system, macros(chat.memory, C, U));
  }
  if (!fld::trim(chat.note).empty()) insert_note(turns, macros(chat.note, C, U), chat.note_depth);

  // instructions for continuing and writing the user's turn (chat services
  // cannot be given the start of a reply to go on from)
  if (task == Task::Continue) {
    Turn t;
    t.role = "user";
    t.text = "[Continue your last message from exactly where it stopped. Do not repeat any of it.]";
    turns.push_back(t);
  }
  if (task == Task::Impersonate) {
    Turn t;
    t.role = "user";
    t.text = "[Write " + U + "'s next message in this chat, in " + U +
             "'s voice and from their point of view. Write only that message, with no name before it.]";
    turns.push_back(t);
  }

  p.turns = turns;
  if (context_tokens > 0) trim_prompt(p, context_tokens, reserve);
  return p;
}

void insert_note(std::vector<Turn> &turns, const std::string &note, int depth) {
  std::string n = fld::trim(note);
  if (n.empty() || turns.empty()) return;
  int at = std::max(0, (int)turns.size() - 1 - std::max(0, depth));
  // the user's message there, or the nearest one before (else after) it
  int k = at;
  while (k >= 0 && turns[k].role != "user") k--;
  if (k < 0)
    for (k = at; k < (int)turns.size() && turns[k].role != "user"; k++) {
    }
  if (k >= (int)turns.size()) return;
  turns[k].text += "\n\n[" + n + "]";
}

std::string clean_reply(const std::string &text, const std::string &user_name, bool trim) {
  std::string t = text;
  if (!user_name.empty()) {
    size_t cut = t.find("\n" + user_name + ":");
    if (cut != std::string::npos) t.resize(cut);
  }
  if (trim) {
    // keep up to the last end of a sentence (and a closing quote or *)
    size_t end = std::string::npos;
    for (size_t i = 0; i < t.size(); i++) {
      char c = t[i];
      bool ell = t.compare(i, 3, "\xe2\x80\xa6") == 0;
      if (c == '.' || c == '!' || c == '?' || c == '\n' || ell) {
        size_t j = i + (ell ? 3 : 1);
        while (j < t.size() && (t[j] == '"' || t[j] == '*' || t[j] == ')' || t[j] == '\'' || t[j] == '_' ||
                                t.compare(j, 3, "\xe2\x80\x9d") == 0))
          j += t.compare(j, 3, "\xe2\x80\x9d") == 0 ? 3 : 1;
        end = j;
        i = j - 1;
      }
    }
    if (end != std::string::npos && end > 0) t.resize(end);
  }
  while (!t.empty() && (t.back() == ' ' || t.back() == '\n' || t.back() == '\t')) t.pop_back();
  return t;
}

void trim_prompt(Prompt &p, int context_tokens, int reserve) {
  if (context_tokens <= 0) return;
  // what fits: the newest messages, as many as the context has room for
  int budget = context_tokens - reserve - estimate_tokens(p.system) - estimate_tokens(p.after) - 16;
  int used = 0, keep = 0;
  for (int i = (int)p.turns.size() - 1; i >= 0; i--) {
    int n = turn_tokens(p.turns[i]);
    if (keep > 0 && used + n > budget) break;
    used += n;
    keep++;
  }
  int drop = (int)p.turns.size() - keep;
  p.dropped += drop;
  p.turns.erase(p.turns.begin(), p.turns.begin() + drop);
}

std::string to_raw(const Prompt &p, const Template &t, Task task, std::vector<std::string> &stop) {
  bool names = t.names || p.character;
  std::string out;
  if (!p.system.empty()) out += t.sys_pre + p.system + t.sys_suf;
  // the instructions for chat services are not needed here: the prompt ends
  // with the start of the text to write instead
  std::vector<const Turn *> real;
  for (auto &turn : p.turns)
    if (turn.source) real.push_back(&turn);
  size_t n = real.size();
  for (size_t i = 0; i < n; i++) {
    const Turn &turn = *real[i];
    bool user = turn.role == "user";
    std::string text = names ? turn.name + ": " + turn.text : turn.text;
    bool open_end = task == Task::Continue && i + 1 == n && !user;
    if (open_end && !p.after.empty()) out += t.sys_pre + p.after + t.sys_suf;
    out += (user ? t.user_pre : t.asst_pre) + text;
    if (!open_end) out += user ? t.user_suf : t.asst_suf;
  }
  if (task != Task::Continue) {
    if (!p.after.empty()) out += t.sys_pre + p.after + t.sys_suf;
    if (task == Task::Impersonate)
      out += t.user_pre + (names ? p.user_name + ":" : "");
    else
      out += t.asst_pre + (names ? p.char_name + ":" : "");
  }
  stop = t.stop;
  if (names) {
    if (task == Task::Impersonate)
      stop.push_back("\n" + p.char_name + ":");
    else
      stop.push_back("\n" + p.user_name + ":");
  }
  return out;
}

} // namespace aichat
