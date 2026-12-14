// fl-ai-chat: a client for AI services. It chats with cloud models (OpenAI,
// Claude, DeepSeek, Gemini, OpenRouter, Mistral, Groq, BeaverNet), the AI
// Horde, and models on this computer (KoboldCpp, llama.cpp, Ollama, LM
// Studio); makes pictures (OpenAI, AI Horde, KoboldCpp, Automatic1111,
// ComfyUI), music and sound (ComfyUI) and speech (OpenAI, KoboldCpp); and
// sends pictures, recordings and documents with messages where the service
// takes them. Character cards (V1/V2/V3, PNG or JSON) give a character chat
// for role-play, with personas, lorebooks and alternate greetings.
#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Hold_Browser.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Input_Choice.H>
#include <FL/Fl_PNG_Image.H>
#include <FL/Fl_Text_Buffer.H>
#include <FL/Fl_Text_Editor.H>
#include <FL/fl_ask.H>
#include <FL/fl_draw.H>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <unistd.h>

#include "backend.h"
#include "card.h"
#include "chat_view.h"
#include "codec.h"
#include "dialogs.h"
#include "fld/avatar.h"
#include "fld/file_dialog.h"
#include "fld/i18n.h"
#include "fld/icons.h"
#include "fld/menus.h"
#include "fld/mime.h"
#include "fld/theme.h"
#include "fld/util.h"
#include "fld/widgets.h"
#include "keys.h"
#include "prompt.h"
#include "store.h"
#include "transfer.h"

using namespace aichat;

namespace {

// ---- what runs ------------------------------------------------------------------

enum class JobKind { Reply, Regenerate, Continue, Impersonate, Media };

struct Running {
  std::mutex mu;
  std::string text, reasoning, status;
  bool done = false;
  Result result;
  Http http;
  std::thread th;
  JobKind kind = JobKind::Reply;
  int target = -1;
  std::string model;
};

struct ModelList {
  std::mutex mu;
  std::map<std::string, std::vector<std::string>> lists; // backend|mode → models
  std::map<std::string, std::string> errors;
  std::set<std::string> loading;
};

struct State {
  Settings settings;
  Chat chat;
  bool has_card = false;
  Card card;
  std::string card_png;
  Fl_Image *avatar = nullptr, *user_avatar = nullptr;
  std::string user_avatar_path;
  std::vector<ChatInfo> chats;
  std::vector<CharInfo> chars;
  std::vector<Fl_Image *> char_icons;
  std::map<std::string, Fl_Image *> chat_icons; // a character's file → its small picture
  std::string chat_filter;
  std::vector<Attachment> pending;
  std::vector<Mode> modes; // the mode menu's entries
  std::unique_ptr<Running> run;
  ModelList models;
} S;

Fl_Double_Window *g_win;
fld::Tabs *g_side;
Fl_Hold_Browser *g_chat_list, *g_char_list;
Fl_Choice *g_backend, *g_mode;
Fl_Input_Choice *g_model;
ChatView *g_view;
Fl_Text_Buffer *g_input_buf;
Fl_Text_Editor *g_input;
Fl_Box *g_attached, *g_status;
Fl_Button *g_send, *g_attach, *g_clear_files, *g_write_mine, *g_continue, *g_settings_b;
Fl_Group *g_bottom;
Fl_Input *g_search;
int g_bottom_h = 0; // the bottom's height, which grows with what is typed

void send();
void stop();
void import_chats(const std::vector<std::string> &paths);
void message_action(int i, ChatView::Action a, int arg);
void update_controls();
void refresh_chat_list();
void save();

BackendConfig *backend() { return find_backend(S.settings, S.chat.backend); }

// A menu item's label: '/' would make a submenu, '&' a shortcut
std::string item_label(const std::string &s) {
  std::string out;
  for (char c : s) {
    if (c == '/' || c == '\\' || c == '&' || c == '_' || c == '@') out += '\\';
    out += c;
  }
  return out;
}

bool busy() { return S.run != nullptr; }

void set_status(const std::string &s) {
  g_status->copy_label(s.c_str());
  g_status->redraw();
}

std::string models_key(const BackendConfig &c, Mode m) {
  bool media = m == Mode::Image || m == Mode::Audio;
  return c.name + "|" + (media ? "media" : "text");
}

// the model the chat uses in its mode
std::string &chat_model() { return S.chat.mode == Mode::Chat ? S.chat.model : S.chat.media_model; }

std::string current_model() {
  BackendConfig *b = backend();
  std::string m = chat_model();
  if (!m.empty() || !b) return m;
  if (S.chat.mode == Mode::Chat) return b->model;
  if (S.chat.mode == Mode::Image) return b->image_model;
  if (S.chat.mode == Mode::Speech) return b->speech_model;
  return "";
}

// ---- the model menu -------------------------------------------------------------

void apply_models(void *);

void fetch_models() {
  BackendConfig *b = backend();
  if (!b) return;
  Mode m = S.chat.mode;
  if (m == Mode::Speech) return;
  std::string k = models_key(*b, m);
  {
    std::lock_guard<std::mutex> l(S.models.mu);
    if (S.models.lists.count(k) || S.models.loading.count(k)) return;
    S.models.loading.insert(k);
  }
  BackendConfig cfg = *b;
  cfg.key = load_key(cfg);
  std::thread([cfg, m, k] {
    Http http;
    std::vector<std::string> list;
    std::string err;
    list_models(cfg, m == Mode::Audio ? Mode::Image : m, http, list, err);
    {
      std::lock_guard<std::mutex> l(S.models.mu);
      S.models.loading.erase(k);
      S.models.lists[k] = list;
      S.models.errors[k] = err;
    }
    Fl::awake(apply_models, nullptr);
  }).detach();
}

void apply_models(void *) {
  BackendConfig *b = backend();
  g_model->clear();
  if (!b) return;
  std::vector<std::string> list;
  {
    std::lock_guard<std::mutex> l(S.models.mu);
    auto it = S.models.lists.find(models_key(*b, S.chat.mode));
    if (it != S.models.lists.end()) list = it->second;
  }
  for (auto &m : list) g_model->add(item_label(m).c_str());
  std::string cur = current_model();
  if (cur.empty() && !list.empty() && S.chat.mode != Mode::Speech) {
    chat_model() = list.front();
    cur = list.front();
  }
  g_model->value(cur.c_str());
  g_model->redraw();
}

// ---- the chat on screen ---------------------------------------------------------

void load_card_for_chat() {
  S.has_card = false;
  S.card = Card();
  S.card_png.clear();
  delete S.avatar;
  S.avatar = nullptr;
  if (S.chat.character.empty()) return;
  std::string err;
  if (!load_character(characters_dir() + "/" + S.chat.character, S.card, S.card_png, err)) {
    set_status(fld::format(_("The character card %s is gone: the chat goes on without it."), {S.chat.character}));
    return;
  }
  S.has_card = true;
  std::string sq;
  // large enough for the picture at the top of the chat
  int size = fld::ui_size(240);
  if (!S.card_png.empty()) {
    Fl_PNG_Image img(nullptr, (const unsigned char *)S.card_png.data(), (int)S.card_png.size());
    if (img.w() <= 0 || !fld::avatar_png(&img, size, sq)) sq.clear();
  }
  // no picture: the same coloured initial as in the character list
  if (sq.empty() && !fld::initial_avatar_png(S.card.name, S.card.name, size, sq)) return;
  // the PNG image keeps a pointer to its data: give it its own pixels
  Fl_PNG_Image png(nullptr, (const unsigned char *)sq.data(), (int)sq.size());
  if (png.w() > 0) S.avatar = png.copy();
}

std::string user_name() { return S.settings.persona.name.empty() ? "User" : S.settings.persona.name; }

// The first lines of the card's notes from its maker, under its name
std::string tagline() {
  std::string t = fld::trim(S.card.creator_notes);
  if (t.empty()) return "";
  size_t para = t.find("\n\n");
  if (para != std::string::npos) t = t.substr(0, para);
  for (auto &c : t)
    if (c == '\n') c = ' ';
  // notes are often HTML: leave the tags out
  std::string out;
  bool tag = false;
  for (char c : t) {
    if (c == '<') tag = true;
    else if (c == '>') tag = false;
    else if (!tag) out += c;
  }
  out = fld::trim(out);
  return out.size() > 220 ? utf8_cut(out, 210) + "\xe2\x80\xa6" : out;
}

void apply_people() {
  if (S.user_avatar_path != S.settings.persona.picture) {
    delete S.user_avatar;
    S.user_avatar = S.settings.persona.picture.empty() ? nullptr : fld::load_image(S.settings.persona.picture);
    S.user_avatar_path = S.settings.persona.picture;
  }
  g_view->set_people(S.has_card ? S.card.name : "", S.settings.persona.name, S.avatar, S.user_avatar, S.has_card,
                     S.has_card ? tagline() : "");
}

void show_chat() {
  load_card_for_chat();
  apply_people();
  g_view->set_chat(&S.chat);
  std::string title = _("AI Chat");
  if (S.has_card) title = S.card.name + " \xe2\x80\x94 " + title;
  g_win->copy_label(title.c_str());
  update_controls();
  apply_models(nullptr);
  fetch_models();
}

void new_chat(const std::string &character = "") {
  if (busy()) return;
  Chat c;
  c.backend = S.chat.backend.empty() ? S.settings.last_backend : S.chat.backend;
  if (!find_backend(S.settings, c.backend) && !S.settings.backends.empty()) c.backend = S.settings.backends[0].name;
  c.model = S.chat.backend == c.backend ? S.chat.model : "";
  c.params = S.chat.params;
  c.character = character;
  S.chat = c;
  S.pending.clear();
  if (!character.empty()) {
    load_card_for_chat();
    if (S.has_card) {
      S.chat.title = S.card.name;
      std::string first = macros(S.card.first_mes, S.card.name, user_name());
      if (!fld::trim(first).empty()) {
        Message m;
        m.role = "assistant";
        m.name = S.card.name;
        m.text = first;
        m.time = time(nullptr);
        // the other greetings are the first message's other versions
        for (auto &g : S.card.alternate_greetings) {
          if (m.versions.empty()) m.versions.push_back(first);
          m.versions.push_back(macros(g, S.card.name, user_name()));
        }
        S.chat.messages.push_back(m);
      }
      save();
      refresh_chat_list();
    }
  }
  g_chat_list->deselect();
  show_chat();
  g_input->take_focus();
}

void open_chat(const std::string &id) {
  if (busy() || id == S.chat.id) return;
  Chat c;
  if (!load_chat(chats_dir(), id, c)) {
    set_status(_("The chat could not be read."));
    return;
  }
  S.chat = c;
  S.pending.clear();
  if (!find_backend(S.settings, S.chat.backend) && !S.settings.backends.empty())
    S.chat.backend = S.settings.backends[0].name;
  for (size_t i = 0; i < S.chats.size(); i++)
    if (S.chats[i].id == id) g_chat_list->select((int)i + 1);
  show_chat();
}

void save() {
  if (S.chat.messages.empty()) return;
  if (!save_chat(S.chat, chats_dir())) set_status(_("The chat could not be saved."));
}

// ---- lists -----------------------------------------------------------------------

Fl_Image *char_icon(const std::string &file, const std::string &name, int size);

void refresh_chat_list() {
  S.chats.clear();
  std::string f = fld::lower(fld::trim(S.chat_filter));
  for (auto &c : list_chats(chats_dir()))
    if (f.empty() || fld::lower(c.title).find(f) != std::string::npos) S.chats.push_back(c);
  g_chat_list->clear();
  int size = fld::ui_size(24);
  for (auto &c : S.chats) {
    std::string label = c.title.empty() ? _("New chat") : c.title;
    g_chat_list->add(label.c_str());
    if (!c.character.empty()) {
      Fl_Image *&icon = S.chat_icons[c.character];
      if (!icon) icon = char_icon(c.character, c.title, size);
      if (icon) g_chat_list->icon(g_chat_list->size(), icon);
    }
    if (c.id == S.chat.id) g_chat_list->select(g_chat_list->size());
  }
}

// A character's picture as a small circle (its initial when it has none)
Fl_Image *char_icon(const std::string &file, const std::string &name, int size) {
  Card card;
  std::string png, err, sq;
  Fl_Image *icon = nullptr;
  if (load_character(characters_dir() + "/" + file, card, png, err) && !png.empty()) {
    Fl_PNG_Image img(nullptr, (const unsigned char *)png.data(), (int)png.size());
    if (img.w() > 0) icon = fld::avatar_image(&img, size, true);
  }
  std::string n = card.name.empty() ? name : card.name;
  if (!icon && fld::initial_avatar_png(n, n, size, sq)) {
    Fl_PNG_Image img(nullptr, (const unsigned char *)sq.data(), (int)sq.size());
    // the PNG image keeps a pointer to its data: give it its own pixels
    if (img.w() > 0) icon = img.copy();
  }
  return icon;
}

void refresh_char_list() {
  for (auto *i : S.char_icons) delete i;
  S.char_icons.clear();
  S.chars = list_characters(characters_dir());
  g_char_list->clear();
  int size = fld::ui_size(48);
  for (auto &c : S.chars) {
    g_char_list->add(c.name.c_str());
    if (Fl_Image *icon = char_icon(c.file, c.name, size)) {
      S.char_icons.push_back(icon);
      g_char_list->icon(g_char_list->size(), icon);
    }
  }
  // the chat list's pictures again, as the cards may have changed
  g_chat_list->clear();
  for (auto &i : S.chat_icons) delete i.second;
  S.chat_icons.clear();
  refresh_chat_list();
}

const CharInfo *selected_char() {
  int v = g_char_list->value();
  return v > 0 && v <= (int)S.chars.size() ? &S.chars[v - 1] : nullptr;
}

void import_cards(const std::vector<std::string> &paths) {
  int done = 0;
  std::string last;
  for (auto &p : paths) {
    Card card;
    std::string png, err, file;
    if (!load_character(p, card, png, err)) {
      fl_alert("%s", fld::format(_("%s is not a character card: %s."), {fld::basename(p), err}).c_str());
      continue;
    }
    if (save_character(characters_dir(), card, png, file, err)) {
      done++;
      last = file;
    }
  }
  if (!done) return;
  refresh_char_list();
  g_side->value(g_char_list->parent());
  for (size_t i = 0; i < S.chars.size(); i++)
    if (S.chars[i].file == last) g_char_list->select((int)i + 1);
  set_status(fld::format(P_("%d character added.", "%d characters added.", done), {std::to_string(done)}));
}

void import_dialog() {
  fld::FileDialogOptions o;
  o.title = _("Add character cards");
  o.multiple = true;
  o.filters = {{_("Character cards"), {"*.png", "*.json"}, {}}};
  auto r = fld::run_file_dialog(o);
  if (r.ok) import_cards(r.paths);
}

void edit_character(const CharInfo *ci) {
  Card card;
  std::string png, err, file;
  if (ci) {
    file = ci->file;
    if (!load_character(characters_dir() + "/" + file, card, png, err)) {
      fl_alert("%s", err.c_str());
      return;
    }
  }
  if (!card_dialog(card, png, ci == nullptr)) return;
  if (!save_character(characters_dir(), card, png, file, err)) {
    fl_alert("%s", err.c_str());
    return;
  }
  refresh_char_list();
  for (size_t i = 0; i < S.chars.size(); i++)
    if (S.chars[i].file == file) g_char_list->select((int)i + 1);
  // the open chat with this character sees the changes
  if (S.chat.character == file || (ci && S.chat.character == ci->file)) {
    S.chat.character = file;
    show_chat();
  }
}

void delete_character(const CharInfo *ci) {
  if (!ci) return;
  if (fl_choice("%s", _("Cancel"), _("Delete"), nullptr,
                fld::format(_("Delete the character %s? Chats with it are kept."), {ci->name}).c_str()) != 1)
    return;
  unlink((characters_dir() + "/" + ci->file).c_str());
  refresh_char_list();
}

void delete_chat(int index) {
  if (index < 0 || index >= (int)S.chats.size() || busy()) return;
  ChatInfo c = S.chats[index];
  if (fl_choice(
          "%s", _("Cancel"), _("Delete"), nullptr,
          fld::format(_("Delete the chat “%s” and the files made in it?"), {c.title.empty() ? _("New chat") : c.title})
              .c_str()) != 1)
    return;
  unlink((chats_dir() + "/" + c.id + ".json").c_str());
  std::string out;
  if (!c.id.empty() && c.id.find('/') == std::string::npos) fld::run_capture({"rm", "-rf", "--", media_dir(c.id)}, out);
  if (S.chat.id == c.id) {
    S.chat = Chat();
    new_chat();
  }
  refresh_chat_list();
}

// ---- controls -------------------------------------------------------------------

void fill_backends() {
  g_backend->clear();
  int sel = -1;
  for (size_t i = 0; i < S.settings.backends.size(); i++) {
    g_backend->add(item_label(S.settings.backends[i].name).c_str());
    if (S.settings.backends[i].name == S.chat.backend) sel = (int)i;
  }
  if (sel < 0 && !S.settings.backends.empty()) {
    sel = 0;
    S.chat.backend = S.settings.backends[0].name;
  }
  g_backend->value(sel);
}

void fill_modes() {
  g_mode->clear();
  S.modes.clear();
  BackendConfig *b = backend();
  const std::pair<Mode, const char *> all[] = {{Mode::Chat, _("Chat")},
                                               {Mode::Image, _("Pictures")},
                                               {Mode::Audio, _("Music and sound")},
                                               {Mode::Speech, _("Speech")}};
  for (auto &m : all)
    if (b && can(*b, m.first)) {
      S.modes.push_back(m.first);
      g_mode->add(fld::Menu::text(m.second).c_str());
    }
  if (S.modes.empty()) {
    S.modes.push_back(Mode::Chat);
    g_mode->add(_("Chat"));
  }
  if (std::find(S.modes.begin(), S.modes.end(), S.chat.mode) == S.modes.end()) S.chat.mode = S.modes.front();
  for (size_t i = 0; i < S.modes.size(); i++)
    if (S.modes[i] == S.chat.mode) g_mode->value((int)i);
}

void update_attached() {
  if (S.pending.empty()) {
    g_attached->label("");
    g_clear_files->hide();
  } else {
    std::vector<std::string> names;
    for (auto &a : S.pending) names.push_back(a.name);
    g_attached->copy_label((std::string(_("Attached: ")) + fld::join(names, ", ")).c_str());
    g_clear_files->show();
  }
  g_attached->redraw();
}

void update_controls() {
  fill_backends();
  fill_modes();
  bool b = busy();
  g_send->label(b ? _("Stop") : _("Send"));
  g_send->redraw();
  for (Fl_Widget *w : std::initializer_list<Fl_Widget *>{g_backend, g_mode, g_model, g_attach})
    b ? w->deactivate() : w->activate();
  S.has_card &&S.chat.mode == Mode::Chat ? g_write_mine->show() : g_write_mine->hide();
  b ? g_write_mine->deactivate() : g_write_mine->activate();
  bool can_continue = !b && S.chat.mode == Mode::Chat && !S.chat.messages.empty() &&
                      S.chat.messages.back().role == "assistant" && !S.chat.messages.back().error &&
                      S.chat.messages.back().files.empty() && !S.chat.messages.back().text.empty();
  can_continue ? g_continue->show() : g_continue->hide();
  update_attached();
  const char *empty = "";
  switch (S.chat.mode) {
  case Mode::Chat:
    empty = S.has_card ? _("Say something to start the story.")
                       : _("Ask anything. Attach pictures, recordings or documents with Attach.");
    break;
  case Mode::Image: empty = _("Describe the picture to make. Attach a picture to change it instead."); break;
  case Mode::Audio: empty = _("Describe the music or sound to make."); break;
  case Mode::Speech: empty = _("Write what should be read aloud."); break;
  }
  g_view->set_empty_text(empty);
  g_win->redraw();
}

// ---- jobs -----------------------------------------------------------------------

void poll(void *);

Job make_job(Mode mode, Task task, int upto) {
  Job j;
  BackendConfig *b = backend();
  j.cfg = *b;
  j.cfg.key = load_key(j.cfg);
  j.mode = mode;
  j.task = task;
  j.params = S.chat.params;
  j.model = mode == Mode::Chat ? (S.chat.model.empty() ? b->model : S.chat.model) : current_model();
  j.media_dir = media_dir(S.chat.id.empty() ? (S.chat.id = new_id()) : S.chat.id);
  j.data_dir = fld::fld_data_dir();
  if (mode == Mode::Chat) {
    Chat upto_chat = S.chat;
    upto_chat.messages.resize(std::min((size_t)upto, upto_chat.messages.size()));
    // pictures and sounds made in the chat are not sent back
    for (auto &m : upto_chat.messages)
      if (m.role == "assistant") m.files.clear();
    int reserve = S.chat.params.max_tokens > 0 ? S.chat.params.max_tokens : 1024;
    bool raw = b->type == Type::Kobold || b->type == Type::Horde; // these trim for their own context
    j.prompt = build_prompt(upto_chat, S.has_card ? &S.card : nullptr, S.settings.persona, task,
                            raw ? 0 : S.chat.params.context, reserve);
  }
  return j;
}

void start(JobKind kind, int target, const Job &job) {
  S.run.reset(new Running);
  Running *r = S.run.get();
  r->kind = kind;
  r->target = target;
  r->model = job.model;
  Events ev;
  ev.text = [r](const std::string &s) {
    std::lock_guard<std::mutex> l(r->mu);
    r->text += s;
  };
  ev.reasoning = [r](const std::string &s) {
    std::lock_guard<std::mutex> l(r->mu);
    r->reasoning += s;
  };
  ev.status = [r](const std::string &s) {
    std::lock_guard<std::mutex> l(r->mu);
    r->status = s;
  };
  r->th = std::thread([r, job, ev] {
    Result res = generate(job, r->http, ev);
    std::lock_guard<std::mutex> l(r->mu);
    r->result = res;
    r->done = true;
    Fl::awake();
  });
  if (target >= 0) g_view->set_busy(target);
  set_status(_("Sending…"));
  update_controls();
  Fl::add_timeout(0.05, poll);
}

void finish() {
  Running *r = S.run.get();
  r->th.join();
  Result res = r->result;
  JobKind kind = r->kind;
  int t = r->target;
  bool valid = t >= 0 && t < (int)S.chat.messages.size();
  std::string status = res.note;
  if (kind == JobKind::Impersonate) {
    if (!res.ok) status = res.error;
  } else if (valid) {
    Message &m = S.chat.messages[t];
    if (kind == JobKind::Media) {
      if (res.ok) {
        m.files = res.files;
        m.text = res.text;
      } else {
        m.error = true;
        m.text = res.error;
      }
    } else if (!res.ok && m.text.empty()) {
      if (kind == JobKind::Regenerate && m.versions.size() > 1) {
        // the empty new version goes again
        m.versions.pop_back();
        m.show_version((int)m.versions.size() - 1);
        if (m.versions.size() == 1) m.versions.clear();
        status = res.error;
      } else {
        m.error = true;
        m.text = res.error;
      }
    } else {
      if (!res.ok) status = res.error;
      // the model writing the user's part, and an unfinished last sentence, are cut off
      bool clean = S.has_card || S.chat.trim_sentences;
      std::string who = S.has_card ? user_name() : "";
      if (kind == JobKind::Continue) {
        m.blocks_version = -1; // the text is not Claude's reply as it was
        if (clean) m.set_text(clean_reply(m.text, who, S.chat.trim_sentences));
      } else {
        std::string t = res.text.empty() && !res.ok ? m.text : res.text;
        bool changed = false;
        if (clean && !t.empty()) {
          std::string c = clean_reply(t, who, S.chat.trim_sentences);
          changed = !c.empty() && c != t;
          if (changed) t = c;
        }
        m.set_text(t);
        m.reasoning = res.reasoning;
        m.blocks = res.blocks;
        m.blocks_model = r->model;
        // a reply that was cut is not Claude's as it was
        m.blocks_version = res.blocks.empty() || changed ? -1 : m.current;
      }
      if (res.text.empty() && m.text.empty() && res.ok) {
        m.error = true;
        m.text = _("The reply was empty.");
      }
    }
  }
  S.run.reset();
  g_view->set_busy(-1);
  set_status(status);
  save();
  refresh_chat_list();
  update_controls();
  g_view->refresh();
  if (kind == JobKind::Impersonate) g_input->take_focus();
}

void poll(void *) {
  Running *r = S.run.get();
  if (!r) return;
  std::string text, reasoning, status;
  bool done;
  {
    std::lock_guard<std::mutex> l(r->mu);
    text.swap(r->text);
    reasoning.swap(r->reasoning);
    status.swap(r->status);
    done = r->done;
  }
  if (!status.empty()) set_status(status);
  if (!text.empty() || !reasoning.empty()) {
    if (r->kind == JobKind::Impersonate) {
      g_input_buf->append(text.c_str());
      g_input->insert_position(g_input_buf->length());
      g_input->show_insert_position();
    } else if (r->target >= 0 && r->target < (int)S.chat.messages.size()) {
      Message &m = S.chat.messages[r->target];
      if (!text.empty()) m.set_text(m.text + text);
      m.reasoning += reasoning;
      g_view->refresh_message(r->target);
    }
    if (status.empty() && !text.empty()) set_status(_("Writing…"));
  }
  if (done)
    finish();
  else
    Fl::repeat_timeout(0.05, poll);
}

void stop() {
  if (S.run) {
    S.run->http.cancel();
    set_status(_("Stopping…"));
  }
}

bool can_run() {
  BackendConfig *b = backend();
  if (!b) {
    fl_alert("%s", _("Add a service first, in Services."));
    return false;
  }
  if (!can(*b, S.chat.mode)) {
    set_status(_("This service cannot do that."));
    return false;
  }
  return true;
}

Message new_reply() {
  Message a;
  a.role = "assistant";
  a.name = S.has_card ? S.card.name : "";
  a.time = time(nullptr);
  return a;
}

std::string input_text() {
  char *t = g_input_buf->text();
  std::string s = t ? t : "";
  free(t);
  return fld::trim(s);
}

void send() {
  if (busy()) {
    stop();
    return;
  }
  if (!can_run()) return;
  std::string text = input_text();
  bool typed = !text.empty();
  std::vector<Attachment> files = S.pending;
  Mode mode = S.chat.mode;
  if (mode != Mode::Chat && text.empty()) {
    // reading the last reply aloud needs nothing typed
    if (mode == Mode::Speech)
      for (auto it = S.chat.messages.rbegin(); it != S.chat.messages.rend() && text.empty(); ++it)
        if (it->role == "assistant" && !it->error) text = it->text;
    if (text.empty()) {
      set_status(_("Write what to make first."));
      return;
    }
  }
  if (typed || !files.empty()) {
    Message u;
    u.role = "user";
    u.name = S.has_card ? user_name() : "";
    u.text = text;
    u.files = files;
    u.time = time(nullptr);
    S.chat.messages.push_back(u);
  } else if (S.chat.messages.empty()) {
    return;
  }
  S.chat.messages.push_back(new_reply());
  int target = (int)S.chat.messages.size() - 1;
  g_input_buf->text("");
  S.pending.clear();
  Job job = make_job(mode, Task::Reply, target);
  if (mode != Mode::Chat) {
    job.text = text;
    for (auto &f : files)
      if (f.kind == Kind::Image) job.inputs.push_back(f);
  }
  save();
  refresh_chat_list();
  g_view->refresh(true);
  start(mode == Mode::Chat ? JobKind::Reply : JobKind::Media, target, job);
}

int last_index() { return (int)S.chat.messages.size() - 1; }

void regenerate(int i) {
  if (busy() || i != last_index() || !can_run()) return;
  Message &m = S.chat.messages[i];
  if (m.role != "assistant") return;
  bool media = !m.files.empty() || S.chat.mode != Mode::Chat;
  if (media) {
    // the same request again: the user's message before it
    std::string text;
    std::vector<Attachment> inputs;
    for (int k = i - 1; k >= 0; k--)
      if (S.chat.messages[k].role == "user") {
        text = S.chat.messages[k].text;
        for (auto &f : S.chat.messages[k].files)
          if (f.kind == Kind::Image) inputs.push_back(f);
        break;
      }
    m.files.clear();
    m.error = false;
    m.text.clear();
    Job job = make_job(S.chat.mode, Task::Reply, i);
    job.text = text;
    job.inputs = inputs;
    start(JobKind::Media, i, job);
    return;
  }
  if (m.error) {
    m.error = false;
    m.text.clear();
    m.versions.clear();
    m.current = 0;
  } else {
    m.add_version("");
  }
  m.reasoning.clear();
  Job job = make_job(Mode::Chat, Task::Reply, i);
  start(JobKind::Regenerate, i, job);
}

void continue_reply(int i) {
  if (busy() || i != last_index() || !can_run() || S.chat.mode != Mode::Chat) return;
  if (S.chat.messages[i].role != "assistant" || S.chat.messages[i].error) return;
  Job job = make_job(Mode::Chat, Task::Continue, i + 1);
  start(JobKind::Continue, i, job);
}

void write_mine() {
  if (busy() || !can_run() || S.chat.mode != Mode::Chat) return;
  g_input_buf->text("");
  Job job = make_job(Mode::Chat, Task::Impersonate, (int)S.chat.messages.size());
  start(JobKind::Impersonate, -1, job);
}

void read_aloud(int i) {
  BackendConfig *b = backend();
  if (busy() || !b || !can(*b, Mode::Speech)) return;
  std::string text = S.chat.messages[i].text;
  S.chat.messages.push_back(new_reply());
  int target = last_index();
  Job job = make_job(Mode::Speech, Task::Reply, target);
  job.text = text;
  g_view->refresh(true);
  start(JobKind::Media, target, job);
}

// ---- attachments ----------------------------------------------------------------

void attach(const std::vector<std::string> &paths) {
  if (S.chat.id.empty()) S.chat.id = new_id();
  std::string dir = media_dir(S.chat.id);
  fld::mkdir_p(dir, 0700);
  for (auto &p : paths) {
    Attachment a = attachment_for(p);
    if (a.kind == Kind::Other) {
      set_status(fld::format(_("%s is not a picture, recording or document."), {a.name}));
      continue;
    }
    // a copy is kept with the chat
    std::string data, copy = fld::unique_name(dir, a.name);
    if (!fld::read_file(p, data, 64u << 20) || !fld::write_file(copy, data)) {
      set_status(fld::format(_("%s could not be read (or is larger than 64 MB)."), {a.name}));
      continue;
    }
    Attachment c = attachment_for(copy);
    c.name = a.name;
    S.pending.push_back(c);
  }
  update_attached();
}

void attach_dialog() {
  fld::FileDialogOptions o;
  o.title = _("Attach files");
  o.multiple = true;
  o.filters = {{_("Pictures, recordings and documents"),
                {"*.png", "*.jpg", "*.jpeg", "*.webp", "*.gif", "*.mp3", "*.wav", "*.ogg", "*.flac", "*.m4a", "*.opus",
                 "*.pdf", "*.txt", "*.md", "*.odt", "*.docx", "*.html", "*.csv", "*.json"},
                {}},
               {_("All files"), {"*"}, {}}};
  auto r = fld::run_file_dialog(o);
  if (r.ok) attach(r.paths);
}

// The input: Enter sends, Shift+Enter starts a new line; files dropped on
// it are attached
class InputEditor : public Fl_Text_Editor {
public:
  InputEditor(int X, int Y, int W, int H) : Fl_Text_Editor(X, Y, W, H) {}
  int handle(int e) override {
    if (e == FL_KEYBOARD && (Fl::event_key() == FL_Enter || Fl::event_key() == FL_KP_Enter) &&
        !(Fl::event_state() & FL_SHIFT)) {
      send();
      return 1;
    }
    // with nothing typed, ← and → go between the versions of the last reply
    // (→ on the newest writes another), as in SillyTavern
    if (e == FL_KEYBOARD && (Fl::event_key() == FL_Left || Fl::event_key() == FL_Right) &&
        !(Fl::event_state() & (FL_SHIFT | FL_CTRL | FL_ALT | FL_META)) && buffer()->length() == 0 &&
        !S.chat.messages.empty() && S.chat.messages.back().role == "assistant" && S.chat.mode == Mode::Chat) {
      int i = (int)S.chat.messages.size() - 1;
      const Message &m = S.chat.messages[i];
      if (Fl::event_key() == FL_Left && m.current > 0)
        message_action(i, ChatView::Prev, 0);
      else if (Fl::event_key() == FL_Right && !m.error)
        message_action(i, ChatView::Next, 0);
      return 1;
    }
    if (e == FL_PASTE && Fl::event_text()) {
      std::vector<std::string> files;
      bool all = true;
      for (auto &line : fld::split(Fl::event_text(), '\n')) {
        std::string l = fld::trim(line);
        if (l.empty()) continue;
        if (fld::starts_with(l, "file://"))
          files.push_back(fld::uri_decode(l.substr(7)));
        else
          all = false;
      }
      if (all && !files.empty()) {
        // chats exported before are imported; anything else is attached
        std::vector<std::string> chats, other;
        for (auto &f : files)
          (fld::extension(f) == "jsonl" || fld::extension(f) == "zip" ? chats : other).push_back(f);
        if (!chats.empty()) import_chats(chats);
        if (!other.empty()) attach(other);
        return 1;
      }
    }
    return Fl_Text_Editor::handle(e);
  }
};

// ---- the message menu -----------------------------------------------------------

void save_file_as(const Attachment &a) {
  fld::FileDialogOptions o;
  o.mode = fld::FileDialogOptions::SAVE;
  o.title = _("Save the file");
  o.name = a.name;
  auto r = fld::run_file_dialog(o);
  if (!r.ok || r.paths.empty()) return;
  std::string data;
  if (!fld::read_file(a.path, data, 1u << 30) || !fld::write_file(r.paths[0], data))
    fl_alert("%s", _("The file could not be saved."));
}

void copy_message(int i) {
  const std::string &t = S.chat.messages[i].text;
  Fl::copy(t.c_str(), (int)t.size(), 1);
  set_status(_("Copied."));
}

void edit_message(int i) {
  if (busy()) return;
  Message &m = S.chat.messages[i];
  std::string t = m.text;
  if (!edit_text_dialog(_("Edit the message"), t)) return;
  m.set_text(t);
  m.error = false;
  m.blocks_version = -1; // no longer Claude's reply as it was
  save();
  g_view->refresh();
  update_controls();
}

void delete_message(int i) {
  if (busy()) return;
  S.chat.messages.erase(S.chat.messages.begin() + i);
  save();
  g_view->refresh();
  update_controls();
}

// A new chat with the messages up to this one: a story told another way
void branch_from(int i) {
  if (busy()) return;
  save();
  Chat c = S.chat;
  c.id.clear();
  c.created = 0;
  c.messages.resize(i + 1);
  c.title = (S.chat.title.empty() ? std::string(_("Chat")) : S.chat.title) + " " + _("(branch)");
  // the branch keeps its own copies of the files
  std::string dir = media_dir(c.id = new_id());
  for (auto &m : c.messages)
    for (auto &a : m.files) {
      std::string data;
      if (!fld::read_file(a.path, data, 1u << 30)) continue;
      fld::mkdir_p(dir, 0700);
      std::string copy = fld::unique_name(dir, fld::basename(a.path));
      if (fld::write_file(copy, data)) a.path = copy;
    }
  if (!save_chat(c, chats_dir())) {
    set_status(_("The chat could not be saved."));
    return;
  }
  S.chat = c;
  S.pending.clear();
  refresh_chat_list();
  show_chat();
  set_status(_("A new chat from that message."));
}

void message_action(int i, ChatView::Action a, int arg) {
  if (i < 0 || i >= (int)S.chat.messages.size()) return;
  Message &m = S.chat.messages[i];
  switch (a) {
  case ChatView::Prev:
    if (busy()) return;
    m.show_version(m.current - 1);
    save();
    g_view->refresh();
    return;
  case ChatView::Next:
    if (busy()) return;
    if (m.current + 1 < m.count()) {
      m.show_version(m.current + 1);
      save();
      g_view->refresh();
    } else {
      regenerate(i);
    }
    return;
  case ChatView::OpenFile:
    if (arg >= 0 && arg < (int)m.files.size()) fld::open_path(m.files[arg].path);
    return;
  case ChatView::Copy: copy_message(i); return;
  case ChatView::Edit: edit_message(i); return;
  case ChatView::Regenerate: regenerate(i); return;
  case ChatView::Continue: continue_reply(i); return;
  case ChatView::Delete: delete_message(i); return;
  case ChatView::Copied: set_status(_("Copied.")); return;
  case ChatView::Menu: break;
  default: return;
  }
  fld::Menu menu;
  bool last = i == last_index(), b = busy();
  menu.item(_("Copy"), [i] { copy_message(i); });
  if (!b) {
    menu.item(_("Edit…"), [i] { edit_message(i); });
    if (last && m.role == "assistant") {
      menu.item(_("Write again"), [i] { regenerate(i); });
      if (S.chat.mode == Mode::Chat && m.files.empty()) menu.item(_("Continue"), [i] { continue_reply(i); });
    }
    BackendConfig *be = backend();
    if (be && can(*be, Mode::Speech) && !m.text.empty()) menu.item(_("Read aloud"), [i] { read_aloud(i); });
    if (!last) menu.item(_("New chat from here"), [i] { branch_from(i); });
  }
  for (size_t f = 0; f < m.files.size(); f++) {
    if (f == 0) menu.divider();
    Attachment att = m.files[f];
    menu.item(fld::format(_("Open %s"), {att.name}), [att] { fld::open_path(att.path); });
    menu.item(fld::format(_("Save %s as…"), {att.name}), [att] { save_file_as(att); });
  }
  if (!b) {
    menu.divider();
    menu.item(_("Delete"), [i] { delete_message(i); });
    if (!last)
      menu.item(_("Delete this and all after it"), [i] {
        S.chat.messages.resize(i);
        save();
        g_view->refresh();
        update_controls();
      });
  }
  menu.popup();
}

// ---- export and import --------------------------------------------------------------

void export_chat(const std::string &id) {
  if (busy()) return;
  Chat c;
  if (id == S.chat.id)
    c = S.chat;
  else if (!load_chat(chats_dir(), id, c))
    return;
  if (c.messages.empty()) {
    set_status(_("The chat is empty."));
    return;
  }
  std::string char_name, card_path;
  if (!c.character.empty()) {
    Card card;
    std::string png, err;
    card_path = characters_dir() + "/" + c.character;
    if (load_character(card_path, card, png, err))
      char_name = card.name;
    else
      card_path.clear();
  }
  std::string base = safe_file_name(c.title.empty() ? std::string("chat") : c.title);
  if (base.empty()) base = "chat";
  fld::FileDialogOptions o;
  o.mode = fld::FileDialogOptions::SAVE;
  o.title = _("Export the chat");
  o.name = base + ".zip";
  o.filters = {{_("Chat archive, with its pictures and character (.zip)"), {"*.zip"}, {}},
               {_("SillyTavern chat (.jsonl)"), {"*.jsonl"}, {}},
               {_("Markdown transcript (.md)"), {"*.md"}, {}}};
  auto r = fld::run_file_dialog(o);
  if (!r.ok || r.paths.empty()) return;
  std::string path = r.paths[0], ext = fld::extension(path), err;
  if (ext != "zip" && ext != "jsonl" && ext != "md") {
    // the type chosen in the dialog says which
    ext = r.filter == 1 ? "jsonl" : r.filter == 2 ? "md" : "zip";
    path += "." + ext;
  }
  bool ok = false;
  if (ext == "zip") {
    ok = export_archive(c, card_path, path, err);
  } else if (ext == "jsonl") {
    ok = fld::write_file(path, export_st_jsonl(c, user_name(), char_name.empty() ? "Assistant" : char_name));
  } else {
    std::vector<std::pair<std::string, std::string>> copies;
    std::string stem = fld::basename(path);
    stem = stem.substr(0, stem.size() - 3) + "_files";
    std::string md = export_markdown(c, user_name(), char_name, stem, copies);
    ok = fld::write_file(path, md);
    std::string dir = fld::dirname(path) + "/" + stem;
    for (auto &cp : copies) {
      std::string data;
      if (!fld::read_file(cp.first, data, 1u << 30)) continue;
      fld::mkdir_p(dir, 0755);
      ok = fld::write_file(dir + "/" + cp.second, data) && ok;
    }
  }
  if (ok)
    set_status(fld::format(_("Exported to %s."), {fld::basename(path)}));
  else
    fl_alert("%s", fld::format(_("The chat could not be exported: %s."), {err.empty() ? _("cannot write") : err}).c_str());
}

void import_chats(const std::vector<std::string> &paths) {
  if (busy()) return;
  std::string last;
  int done = 0;
  for (auto &p : paths) {
    Imported im;
    std::string err, id = new_id();
    bool ok;
    if (fld::extension(p) == "zip") {
      ok = import_archive(p, media_dir(id), im, err);
    } else {
      std::string text;
      ok = fld::read_file(p, text, 256u << 20) && import_st_jsonl(text, im, err);
      if (!ok && err.empty()) err = _("it could not be read");
    }
    if (!ok) {
      fl_alert("%s", fld::format(_("%s could not be imported: %s."), {fld::basename(p), err}).c_str());
      continue;
    }
    Chat &c = im.chat;
    c.id = id;
    if (!find_backend(S.settings, c.backend)) c.backend = S.chat.backend;
    // the character: the card that came with it, else one here with its name
    if (!im.card_bytes.empty()) {
      Card card;
      std::string png, file, e2;
      if (read_card(im.card_bytes, card, e2)) {
        for (auto &ch : list_characters(characters_dir()))
          if (ch.name == card.name) file = ch.file;
        if (file.empty()) {
          if (im.card_bytes.compare(0, 4, "\x89PNG") == 0) png = im.card_bytes;
          save_character(characters_dir(), card, png, file, e2);
        }
        c.character = file;
      }
    } else if (!im.card_name.empty()) {
      for (auto &ch : list_characters(characters_dir()))
        if (ch.name == im.card_name) c.character = ch.file;
      // names in the chat that are the user's
      for (auto &m : c.messages)
        if (m.role == "user" && c.character.empty()) m.name.clear();
    }
    if (c.title.empty()) c.title = title_for(c);
    if (save_chat(c, chats_dir())) {
      done++;
      last = c.id;
    }
  }
  if (!done) return;
  refresh_char_list();
  refresh_chat_list();
  g_side->value(g_chat_list->parent());
  open_chat(last);
  set_status(fld::format(P_("%d chat imported.", "%d chats imported.", done), {std::to_string(done)}));
}

void import_dialog_chats() {
  fld::FileDialogOptions o;
  o.title = _("Import chats");
  o.multiple = true;
  o.filters = {{_("Chats (.zip, .jsonl)"), {"*.zip", "*.jsonl"}, {}}};
  auto r = fld::run_file_dialog(o);
  if (r.ok) import_chats(r.paths);
}

// ---- the window -----------------------------------------------------------------

void services() {
  if (busy()) return;
  services_dialog(S.settings, S.chat.backend);
  {
    std::lock_guard<std::mutex> l(S.models.mu);
    S.models.lists.clear();
  }
  if (!find_backend(S.settings, S.chat.backend))
    S.chat.backend = S.settings.backends.empty() ? "" : S.settings.backends[0].name;
  update_controls();
  apply_models(nullptr);
  fetch_models();
}

// The input grows with what is typed: from three lines up to a third of
// the window, the chat above getting smaller
void grow_input(void *) {
  if (!g_input || !g_bottom) return;
  fl_font(g_input->textfont(), g_input->textsize());
  int lh = fl_height();
  int lines = std::max(1, g_input->count_lines(0, g_input_buf->length(), true));
  if (g_input_buf->length() > 0 && g_input_buf->char_at(g_input_buf->length() - 1) == '\n') lines++;
  const int base = 132, base_lines = 3; // the input shows 3 lines at the start
  int want = base + std::max(0, lines - base_lines) * lh;
  want = std::min(want, std::max(base, g_win->h() / 3));
  if (want == g_bottom_h) return;
  g_bottom_h = want;
  int W = g_win->w(), H = g_win->h(), top = g_view->y();
  g_view->resize(g_view->x(), top, g_view->w(), H - top - want);
  g_bottom->resize(g_bottom->x(), H - want, g_bottom->w(), want);
  g_win->init_sizes();
  g_win->redraw();
  g_input->show_insert_position();
  (void)W;
}

void build(int W, int H) {
  const fld::Palette &p = fld::palette();
  const int SW = 250, TB = 46, BOT = 132;
  g_win = new Fl_Double_Window(W, H, _("AI Chat"));
  g_win->color(p.bg);

  g_side = new fld::Tabs(0, 0, SW, H);
  Fl_Group *chats = new Fl_Group(0, 30, SW, H - 30, _("Chats"));
  int nbw = SW - 16 - 86;
  Fl_Button *newb = new Fl_Button(8, 38, nbw, 30, _("New chat"));
  newb->callback([](Fl_Widget *, void *) { new_chat(); });
  Fl_Button *impb = new Fl_Button(8 + nbw + 6, 38, 80, 30, _("Import…"));
  impb->tooltip(_("Add chats exported from here (.zip) or from SillyTavern (.jsonl)"));
  impb->callback([](Fl_Widget *, void *) { import_dialog_chats(); });
  g_search = new Fl_Input(8, 74, SW - 16, 28);
  g_search->tooltip(_("Find a chat by its name"));
  g_search->when(FL_WHEN_CHANGED);
  g_search->callback([](Fl_Widget *w, void *) {
    S.chat_filter = ((Fl_Input *)w)->value();
    refresh_chat_list();
  });
  g_chat_list = new Fl_Hold_Browser(8, 108, SW - 16, H - 116);
  g_chat_list->format_char(0);
  g_chat_list->callback([](Fl_Widget *w, void *) {
    int v = ((Fl_Hold_Browser *)w)->value();
    if (v > 0 && v <= (int)S.chats.size()) open_chat(S.chats[v - 1].id);
  });
  fld::set_context_menu(g_chat_list, [](fld::Menu &m) {
    int v = g_chat_list->value();
    if (v <= 0) return;
    m.item(_("Rename…"), [v] {
      if (busy() || v > (int)S.chats.size()) return;
      const char *t = fl_input("%s", S.chats[v - 1].title.c_str(), _("The chat's name:"));
      if (!t) return;
      Chat c;
      if (!load_chat(chats_dir(), S.chats[v - 1].id, c)) return;
      c.title = fld::trim(t);
      save_chat(c, chats_dir());
      if (S.chat.id == c.id) S.chat.title = c.title;
      refresh_chat_list();
    });
    std::string id = S.chats[v - 1].id;
    m.item(_("Export…"), [id] { export_chat(id); });
    m.divider();
    m.item(_("Delete…"), [v] { delete_chat(v - 1); });
  });
  chats->resizable(g_chat_list);
  chats->end();

  Fl_Group *chars = new Fl_Group(0, 30, SW, H - 30, _("Characters"));
  g_char_list = new Fl_Hold_Browser(8, 38, SW - 16, H - 120);
  g_char_list->format_char(0);
  g_char_list->callback([](Fl_Widget *, void *) {
    if (Fl::event_clicks() && selected_char()) {
      Fl::event_clicks(0);
      new_chat(selected_char()->file);
    }
  });
  fld::set_context_menu(g_char_list, [](fld::Menu &m) {
    const CharInfo *c = selected_char();
    if (!c) return;
    std::string file = c->file;
    m.item(_("Start a chat"), [file] { new_chat(file); });
    m.item(_("Edit…"), [] { edit_character(selected_char()); });
    m.item(_("Delete…"), [] { delete_character(selected_char()); });
  });
  int bw = (SW - 24) / 3;
  Fl_Button *chat_b = new Fl_Button(8, H - 76, bw, 30, _("Chat"));
  chat_b->callback([](Fl_Widget *, void *) {
    if (selected_char())
      new_chat(selected_char()->file);
    else
      set_status(_("Choose a character first."));
  });
  Fl_Button *edit_b = new Fl_Button(12 + bw, H - 76, bw, 30, _("Edit"));
  edit_b->callback([](Fl_Widget *, void *) {
    if (selected_char()) edit_character(selected_char());
  });
  Fl_Button *new_b = new Fl_Button(16 + 2 * bw, H - 76, bw, 30, _("New"));
  new_b->callback([](Fl_Widget *, void *) { edit_character(nullptr); });
  Fl_Button *imp_b = new Fl_Button(8, H - 40, SW - 16, 30, _("Add character cards…"));
  imp_b->callback([](Fl_Widget *, void *) { import_dialog(); });
  Fl_Box *cr = new Fl_Box(8, H - 82, SW - 16, 2);
  chars->resizable(cr);
  chars->end();
  g_side->end();
  g_side->resizable(chats);

  // the top bar
  int x = SW + 8, y = 8;
  Fl_Group *top = new Fl_Group(SW, 0, W - SW, TB);
  g_backend = new Fl_Choice(x, y, 190, 30);
  g_backend->tooltip(_("The service"));
  g_backend->callback([](Fl_Widget *w, void *) {
    int v = ((Fl_Choice *)w)->value();
    if (v < 0 || v >= (int)S.settings.backends.size()) return;
    if (S.chat.backend != S.settings.backends[v].name) {
      S.chat.backend = S.settings.backends[v].name;
      S.chat.model.clear();
      S.chat.media_model.clear();
    }
    S.settings.last_backend = S.chat.backend;
    update_controls();
    apply_models(nullptr);
    fetch_models();
    save();
  });
  g_mode = new Fl_Choice(x + 198, y, 150, 30);
  g_mode->tooltip(_("What to make"));
  g_mode->callback([](Fl_Widget *w, void *) {
    int v = ((Fl_Choice *)w)->value();
    if (v < 0 || v >= (int)S.modes.size()) return;
    S.chat.mode = S.modes[v];
    update_controls();
    apply_models(nullptr);
    fetch_models();
    save();
  });
  int mx = x + 356, mw = W - mx - 8 - 2 * 108;
  g_model = new Fl_Input_Choice(mx, y, mw, 30);
  g_model->tooltip(_("The model (type a name, or choose one)"));
  g_model->callback([](Fl_Widget *w, void *) {
    chat_model() = fld::trim(((Fl_Input_Choice *)w)->value());
    save();
  });
  g_model->when(FL_WHEN_CHANGED);
  Fl_Button *settings = g_settings_b = new Fl_Button(W - 8 - 2 * 104 - 4, y, 104, 30, _("Settings"));
  settings->tooltip(_("This chat's settings, and yours"));
  settings->callback([](Fl_Widget *, void *) {
    if (busy()) return;
    if (chat_settings_dialog(S.chat, backend(), S.settings)) {
      save();
      apply_people();
      g_view->refresh();
    }
  });
  Fl_Button *serv = new Fl_Button(W - 8 - 104, y, 104, 30, _("Services"));
  serv->tooltip(_("Add AI services and their keys"));
  serv->callback([](Fl_Widget *, void *) { services(); });
  top->resizable(g_model);
  top->end();

  g_view = new ChatView(SW, TB, W - SW, H - TB - BOT);
  g_view->on_action = message_action;

  // the bottom: what is attached, the input, the buttons, the status
  Fl_Group *bottom = g_bottom = new Fl_Group(SW, H - BOT, W - SW, BOT);
  g_bottom_h = BOT;
  int bx = SW + 8, by = H - BOT + 6, iw = W - bx - 8 - 118;
  g_attached = new Fl_Box(bx, by, iw - 70, 22);
  g_attached->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT | FL_ALIGN_CLIP);
  g_attached->labelcolor(p.fg_dim);
  g_clear_files = new Fl_Button(bx + iw - 66, by, 66, 22, _("Remove"));
  g_clear_files->labelsize(FL_NORMAL_SIZE - 2);
  g_clear_files->tooltip(_("Remove the attached files"));
  g_clear_files->callback([](Fl_Widget *, void *) {
    S.pending.clear();
    update_attached();
  });
  g_input_buf = new Fl_Text_Buffer();
  g_input = new InputEditor(bx, by + 26, iw, BOT - 6 - 26 - 30);
  g_input->buffer(g_input_buf);
  g_input->wrap_mode(Fl_Text_Display::WRAP_AT_BOUNDS, 0);
  g_input->textsize(FL_NORMAL_SIZE + 1);
  g_input->tooltip(_("Enter sends; Shift+Enter starts a new line. With nothing typed, ← and → go between the "
                     "versions of the last reply."));
  g_input_buf->add_modify_callback(
      [](int, int, int, int, const char *, void *) { Fl::add_timeout(0, grow_input); }, nullptr);
  int rx = bx + iw + 8;
  g_send = new fld::ReturnButton(rx, by + 26, 110, 36, _("Send"));
  g_send->callback([](Fl_Widget *, void *) { send(); });
  g_attach = new Fl_Button(rx, by + 66, 110, 30, _("Attach…"));
  g_attach->callback([](Fl_Widget *, void *) { attach_dialog(); });
  g_continue = new Fl_Button(rx - 118, by - 2, 110, 26, _("Continue"));
  g_continue->labelsize(FL_NORMAL_SIZE - 1);
  g_continue->tooltip(_("Let the model write more of its last reply"));
  g_continue->callback([](Fl_Widget *, void *) { continue_reply(last_index()); });
  g_write_mine = new Fl_Button(rx, by - 2, 110, 26, _("Write mine"));
  g_write_mine->labelsize(FL_NORMAL_SIZE - 1);
  g_write_mine->tooltip(_("Let the model write your next message"));
  g_write_mine->callback([](Fl_Widget *, void *) { write_mine(); });
  g_status = new Fl_Box(bx, H - 28, iw, 24);
  g_status->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT | FL_ALIGN_CLIP);
  g_status->labelcolor(p.fg_dim);
  g_status->labelsize(FL_NORMAL_SIZE - 1);
  bottom->resizable(g_input);
  bottom->end();

  g_win->end();
  g_win->resizable(g_view);
  g_win->size_range(760, 480);
  g_win->callback([](Fl_Widget *w, void *) {
    // Escape stops a reply, and never closes the window
    if (Fl::event() == FL_SHORTCUT && Fl::event_key() == FL_Escape) {
      if (busy()) stop();
      return;
    }
    if (busy()) {
      if (fl_choice("%s", _("Keep writing"), _("Stop and close"), nullptr, _("A reply is still being written.")) != 1)
        return;
      S.run->http.cancel();
      S.run->th.join();
    }
    save_settings(S.settings, settings_path());
    w->hide();
  });
  fld::set_window_icon(g_win, "fl-ai-chat");
}

// Ctrl+N a new chat, Ctrl+O attach files, Ctrl+comma this chat's settings,
// Ctrl+E export the chat
int keys(int ev) {
  if (ev != FL_SHORTCUT || !(Fl::event_state() & FL_CTRL) || Fl::modal()) return 0;
  switch (Fl::event_key()) {
  case 'n':
    if (busy()) return 1;
    new_chat();
    return 1;
  case 'o':
    if (g_attach->active()) attach_dialog();
    return 1;
  case ',': g_settings_b->do_callback(); return 1;
  case 'e': export_chat(S.chat.id); return 1;
  }
  return 0;
}

} // namespace

int main(int argc, char **argv) {
  std::vector<std::string> cards;
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "-h" || a == "--help") {
      printf("Usage: fl-ai-chat [CARD...]\n"
             "A client for AI chat, picture and sound services.\n"
             "  CARD   a character card (.png or .json) to add and chat with\n");
      return 0;
    }
    if (!a.empty() && a[0] != '-') cards.push_back(fld::abs_path(a));
  }
  fld::init_app("fl-ai-chat", argc, argv);
  Fl::lock();
  S.settings = load_settings(settings_path());
  build(1100, 760);
  S.chat.backend = S.settings.last_backend;
  refresh_chat_list();
  refresh_char_list();
  Fl::add_handler(keys);
  g_win->show();
  if (!S.chats.empty()) {
    std::string id = S.chats.front().id;
    open_chat(id);
  } else {
    new_chat();
  }
  if (!cards.empty()) {
    import_cards(cards);
    if (selected_char()) new_chat(selected_char()->file);
  }
  return Fl::run();
}
