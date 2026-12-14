// fl-ai-chat: the things a chat is made of (no FLTK here: tested on its own)
#pragma once
#include <ctime>
#include <string>
#include <vector>

namespace aichat {

enum class Kind { Text, Image, Audio, Document, Other };

// A file sent with a message, or made by a service (in the chat's media folder)
struct Attachment {
  std::string path; // absolute
  std::string name; // shown
  std::string mime;
  Kind kind = Kind::Other;
};

struct Message {
  std::string role;                  // "user", "assistant" or "system"
  std::string name;                  // who speaks (character mode), "" otherwise
  std::string text;                  // the version shown: versions[current]
  std::vector<std::string> versions; // replies made again ("swipes"); empty: only text
  int current = 0;
  std::string reasoning; // what the model thought, when it says
  std::vector<Attachment> files;
  // The reply as Claude sent it (content blocks as JSON), sent back unchanged
  // while the message is not edited: thinking blocks must come back as they
  // were. Kept for one version only (blocks_version).
  std::string blocks, blocks_model;
  int blocks_version = -1;
  bool error = false; // a failure shown in the chat, never sent to a service
  time_t time = 0;

  // the number of versions (at least 1)
  int count() const { return versions.empty() ? 1 : (int)versions.size(); }
  void set_text(const std::string &t);    // replaces the shown version
  void add_version(const std::string &t); // a new version, shown
  void show_version(int i);
};

// Settings of one chat (what the ⚙ popover changes)
struct Params {
  // text
  int max_tokens = 0;                                            // 0: the service's default
  int context = 0;                                               // tokens of history to send; 0: all
  double temperature = -1, top_p = -1, min_p = -1, rep_pen = -1; // < 0: not sent
  int top_k = -1;
  std::string effort; // Claude: low, medium, high, xhigh, max; "": the model's default
  // images
  int width = 0, height = 0, steps = 0, count = 1; // 0: the service's default
  double cfg = 0;
  long long seed = -1;
  std::string sampler, negative;
  double denoise = 0.6; // image to image: how much to change
  // audio
  double seconds = 30; // music length
  std::string voice;   // speech
};

enum class Mode { Chat, Image, Audio, Speech };
const char *mode_id(Mode m);
Mode mode_from_id(const std::string &s);

struct Chat {
  std::string id; // file name without .json
  std::string title;
  std::string backend, model;
  std::string media_model; // the model for pictures and sound
  Mode mode = Mode::Chat;
  std::string character; // the card's file name in the characters folder ("": a plain chat)
  std::string system;    // plain chats: the system prompt
  // for stories and role-play (KoboldAI Lite's Memory and Author's Note)
  std::string memory;          // always sent, with the instructions at the top
  std::string note;            // sent close to the end, note_depth messages back
  int note_depth = 4;
  bool trim_sentences = false; // cut a reply's unfinished last sentence
  Params params;
  std::vector<Message> messages;
  time_t created = 0, updated = 0;
};

// Lower-case file extension → MIME type and kind
std::string mime_for(const std::string &path);
Kind kind_for_mime(const std::string &mime);
Attachment attachment_for(const std::string &path);
// The file extension for a MIME type ("png"), "bin" when unknown
std::string extension_for_mime(const std::string &mime);

} // namespace aichat
