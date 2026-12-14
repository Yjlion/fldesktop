// fl-ai-chat: where things are kept. Chats are JSON files in
// ~/.local/share/fldesktop/ai-chat/chats, the files they hold in media/<chat>,
// character cards in characters/ (PNG with the card in it, or JSON). The
// services are in ~/.config/fldesktop/ai-chat.ini; their keys are in the
// keyring, never in these files.
#pragma once
#include <ctime>
#include <string>
#include <vector>

#include "backend.h"
#include "card.h"
#include "prompt.h"
#include "types.h"

namespace aichat {

std::string app_dir(); // created when missing
std::string chats_dir();
std::string characters_dir();
std::string media_dir(const std::string &chat_id);
std::string settings_path();

std::string chat_to_json(const Chat &c);
bool chat_from_json(const std::string &json, Chat &c);
bool save_chat(Chat &c, const std::string &dir); // sets id and title when they are empty
bool load_chat(const std::string &dir, const std::string &id, Chat &c);
struct ChatInfo {
  std::string id, title, character;
  time_t updated = 0;
};
std::vector<ChatInfo> list_chats(const std::string &dir); // newest first
// A short title from the first thing the user wrote
std::string title_for(const Chat &c);

struct Settings {
  std::vector<BackendConfig> backends;
  Persona persona;
  std::string last_backend;
  std::string theme; // "", "light" or "dark"
};
Settings load_settings(const std::string &path);
bool save_settings(const Settings &s, const std::string &path);
BackendConfig *find_backend(Settings &s, const std::string &name);

struct CharInfo {
  std::string file, name;
};
std::vector<CharInfo> list_characters(const std::string &dir);
// Reads a card file; png gets the picture's bytes when it is a PNG
bool load_character(const std::string &path, Card &card, std::string &png, std::string &err);
// Writes the card: into the picture when there is one (PNG), else as JSON.
// file: the file name to use ("": a new one); set to the one written.
bool save_character(const std::string &dir, const Card &card, const std::string &png, std::string &file,
                    std::string &err);

} // namespace aichat
