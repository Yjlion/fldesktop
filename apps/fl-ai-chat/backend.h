// fl-ai-chat: the services it talks to. Each kind of service has a file
// (be_*.cpp) with the requests it makes; those build their request bodies and
// read the replies in functions of their own, which the tests call.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "fld/json.h"
#include "http.h"
#include "prompt.h"
#include "types.h"

namespace aichat {

enum class Type { OpenAI, Anthropic, Horde, Kobold, A1111, Comfy };
const char *type_id(Type t);
Type type_from_id(const std::string &s);

enum Cap : unsigned {
  CapChat = 1,        // text replies
  CapVision = 2,      // pictures in messages
  CapAudioIn = 4,     // sound in messages (inline or written out first)
  CapPdf = 8,         // PDF documents as they are (others: their text)
  CapImage = 16,      // makes pictures
  CapImageEdit = 32,  // changes a picture that is attached
  CapAudio = 64,      // makes music and sounds
  CapSpeech = 128,    // reads text aloud
  CapTranscribe = 256 // writes out what is said in a recording
};

struct Preset {
  const char *id, *label;
  Type type;
  const char *url, *model;
  bool local;
  unsigned caps;
  const char *key_env; // the environment variable with the key ("": none)
  const char *image_model, *speech_model, *transcribe_model;
  const char *default_key; // AI Horde: the anonymous key
  const char *about;
};
const std::vector<Preset> &presets();
const Preset *find_preset(const std::string &id);

struct BackendConfig {
  std::string name;   // shown, and its group in ai-chat.ini
  std::string preset; // a Preset id
  Type type = Type::OpenAI;
  std::string url, model;
  std::string image_model, speech_model, transcribe_model, voice;
  std::string template_id;              // KoboldCpp and AI Horde text: an instruct template
  std::string comfy_image, comfy_audio; // ComfyUI: workflow files ("": the ones that come with the app)
  std::string audio_in;                 // "inline", "transcribe" or "" (no sound in messages)
  unsigned caps = CapChat;
  bool local = false;
  std::string key; // never in the file: the keyring
};
BackendConfig config_from_preset(const Preset &p, const std::string &name);
bool can(const BackendConfig &c, Mode m);
// "https://x/v1/" + "/models" → "https://x/v1/models"
std::string join_url(const std::string &base, const std::string &path);

// One part of a message as a service is sent it
struct Part {
  enum T { Text, Image, Pdf, Audio } t = Text;
  std::string text;             // Text
  std::string mime, name, data; // others: data is base64
};
struct PTurn {
  std::string role;
  std::vector<Part> parts;
  const Message *source = nullptr;
};

// Everything one generation needs (copied: it runs on a thread)
struct Job {
  BackendConfig cfg;
  Mode mode = Mode::Chat;
  Task task = Task::Reply;
  Prompt prompt;
  Params params;
  std::string model;
  std::string text;                                       // Image, Audio, Speech: what to make
  std::vector<Attachment> inputs;                         // Image: a picture to change
  std::string media_dir;                                  // where made files go
  std::string data_dir;                                   // the installed workflows
  std::function<void(const std::string &)> events_status; // set by generate()
};

struct Events {
  std::function<void(const std::string &)> text, reasoning, status;
};

struct Result {
  bool ok = false;
  std::string error;
  std::string text, reasoning;
  std::string blocks; // Claude: the reply's content blocks (JSON)
  std::vector<Attachment> files;
  std::string note; // said after the reply ("stopped: the length limit")
};

Result generate(const Job &job, Http &http, const Events &ev);
bool list_models(const BackendConfig &c, Mode mode, Http &http, std::vector<std::string> &models, std::string &err);

// ---- shared by the be_*.cpp files -------------------------------------------

// The turns with their files read: documents become text (PDFs stay PDFs
// when the service reads them), recordings are written out when the service
// cannot hear them. false (and err) when a file cannot be sent.
bool prepare_turns(const Job &job, Http &http, std::vector<PTurn> &out, std::string &err);
// The message a failed reply carries ("" for none)
std::string error_message(const HttpResponse &r);
// Writes bytes to a new file in dir; the attachment for it
Attachment save_media(const std::string &dir, const std::string &stem, const std::string &bytes,
                      const std::string &mime);
// Downloads a URL into dir
// The same scheme, host and port (a service's key goes only to its own address)
bool same_origin(const std::string &a, const std::string &b);
bool download_media(Http &http, const BackendConfig &c, const std::string &url, const std::string &dir,
                    const std::string &stem, const std::string &mime_hint, Attachment &out, std::string &err);
std::vector<std::string> auth_headers(const BackendConfig &c);
// The text of a document (txt, md, pdf, odt, docx, html); false when it has none
bool document_text(const std::string &path, const std::string &mime, std::string &text, std::string &err);

// Splits "<think>…</think>" at the start of a streamed reply (local
// reasoning models) from the reply itself
class ThinkSplit {
public:
  // adds a piece of the stream; the parts that are now known
  void add(const std::string &piece, std::string &text, std::string &thinking);
  void finish(std::string &text, std::string &thinking);

private:
  enum { Start, Think, Text } state_ = Start;
  std::string buf_;
};

// The prompt with each message's text as prepared (documents and
// recordings written into it): for text completion services
Prompt prepared_prompt(const Prompt &p, const std::vector<PTurn> &turns);
// The pictures (base64) of the last message that has any, at most n
std::vector<std::string> last_images(const std::vector<PTurn> &turns, size_t n);
// Waits, a little at a time, while the request is not stopped
void nap(Http &http, double seconds);
std::string url_encode(const std::string &s);

// The card's post-history instructions after the last user message
void append_after(std::vector<PTurn> &turns, const std::string &after);

// be_openai.cpp
fld::Json openai_messages(const std::string &system, const std::vector<PTurn> &turns, const std::string &after);
fld::Json openai_chat_body(const BackendConfig &c, const std::string &model, const Params &p,
                           const fld::Json &messages);
// one streamed chunk: false when it is not one (or err when it says so)
bool openai_delta(const std::string &data, std::string &text, std::string &reasoning, std::string &finish,
                  std::string &err);
Result openai_chat(const Job &job, const std::vector<PTurn> &turns, Http &http, const Events &ev);
Result openai_image(const Job &job, Http &http, const Events &ev);
Result openai_speech(const Job &job, Http &http, const Events &ev);
bool openai_transcribe(const BackendConfig &c, Http &http, const std::string &path, std::string &text,
                       std::string &err);
bool openai_models(const BackendConfig &c, Http &http, std::vector<std::string> &models, std::string &err);

// be_anthropic.cpp
extern const char *const kAnthropicVersion;
bool claude_modern(const std::string &model);    // adaptive thinking, effort, block binding
bool claude_fallbacks(const std::string &model); // server-side refusal fallbacks
fld::Json anthropic_body(const std::string &model, const Params &p, const std::string &system,
                         const std::vector<PTurn> &turns, const std::string &after);
// Rebuilds the reply's content blocks from the stream's events
struct ClaudeStream {
  struct Block {
    fld::Json start; // content_block_start's block
    std::string text, thinking, signature;
    fld::Json citations = fld::Json::array();
    bool used = false;
  };
  std::vector<Block> open; // by index
  std::string stop_reason, error;
  // the text and thinking the event added
  void event(const std::string &type, const std::string &data, std::string &text, std::string &thinking);
  std::string blocks_json() const;
};
Result anthropic_chat(const Job &job, const std::vector<PTurn> &turns, Http &http, const Events &ev);
bool anthropic_models(const BackendConfig &c, Http &http, std::vector<std::string> &models, std::string &err);

// be_kobold.cpp
fld::Json kobold_body(const std::string &prompt, const Params &p, const std::vector<std::string> &stop,
                      const std::vector<std::string> &images, int max_context);
Result kobold_chat(const Job &job, const std::vector<PTurn> &turns, Http &http, const Events &ev);
Result kobold_speech(const Job &job, Http &http, const Events &ev);
bool kobold_transcribe(const BackendConfig &c, Http &http, const std::string &path, std::string &text,
                       std::string &err);
bool kobold_models(const BackendConfig &c, Http &http, std::vector<std::string> &models, std::string &err);

// be_a1111.cpp (also KoboldCpp's pictures)
fld::Json a1111_body(const Job &job, const std::string &init_b64);
Result a1111_image(const Job &job, Http &http, const Events &ev);
bool a1111_models(const BackendConfig &c, Http &http, std::vector<std::string> &models, std::string &err);

// be_horde.cpp
fld::Json horde_text_body(const std::string &prompt, const Params &p, const std::vector<std::string> &stop,
                          const std::string &model);
fld::Json horde_image_body(const Job &job, const std::string &init_b64);
std::string horde_wait_text(const fld::Json &status); // "In the queue: 3rd" …
Result horde_chat(const Job &job, const std::vector<PTurn> &turns, Http &http, const Events &ev);
Result horde_image(const Job &job, Http &http, const Events &ev);
bool horde_models(const BackendConfig &c, Mode mode, Http &http, std::vector<std::string> &models, std::string &err);

// be_comfy.cpp
struct ComfyValues {
  std::string prompt, negative, model, image;
  long long seed = 0;
  int width = 1024, height = 1024, steps = 20;
  double cfg = 7, seconds = 30, denoise = 0.6;
};
// The workflow with its %placeholders% filled in: a string that is only a
// placeholder becomes the value (a number for numbers), others get the text
fld::Json comfy_fill(const fld::Json &workflow, const ComfyValues &v);
// The files a finished prompt made: (filename, subfolder, type)
struct ComfyOutput {
  std::string filename, subfolder, type;
};
std::vector<ComfyOutput> comfy_outputs(const fld::Json &history_entry);
Result comfy_generate(const Job &job, Http &http, const Events &ev);
bool comfy_models(const BackendConfig &c, Http &http, std::vector<std::string> &models, std::string &err);

} // namespace aichat
