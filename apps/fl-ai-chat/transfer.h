// fl-ai-chat: chats in and out. An archive (.zip) holds a chat as it is
// kept here, with its pictures and sounds and its character card, so
// nothing is lost; SillyTavern's chat logs (.jsonl) move role-play chats
// between the two; Markdown is a transcript to read or print.
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "types.h"

namespace aichat {

// The chat (and card_path, its card file, when there is one) as a zip
bool export_archive(const Chat &c, const std::string &card_path, const std::string &zip, std::string &err);

struct Imported {
  Chat chat;
  std::string card_name;      // the character the chat is with ("": none)
  std::string card_bytes;     // the card file in the archive ("": none)
  std::string card_file_name; // its name there
};
// Reads an archive made by export_archive: the chat gets a new id, and its
// files are written to media_dir (names made safe, sizes limited)
bool import_archive(const std::string &zip, const std::string &media_dir, Imported &out, std::string &err);

// SillyTavern: a header line, then one message on each line
std::string export_st_jsonl(const Chat &c, const std::string &user_name, const std::string &char_name);
bool import_st_jsonl(const std::string &text, Imported &out, std::string &err);

// A transcript; pictures are linked as files_dir/<name>, and copies gets
// the files to put there (from, name)
std::string export_markdown(const Chat &c, const std::string &user_name, const std::string &char_name,
                            const std::string &files_dir, std::vector<std::pair<std::string, std::string>> &copies);

// A file name from text that is safe to write in a folder ("" when nothing is left)
std::string safe_file_name(const std::string &name);

} // namespace aichat
