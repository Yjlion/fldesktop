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

#include "chat_app.h"

namespace chatapp {

State S;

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

void new_chat(const std::string &character) {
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

Fl_Text_Editor *make_input_editor(int X, int Y, int W, int H) { return new InputEditor(X, Y, W, H); }

} // namespace chatapp

using namespace chatapp;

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
