// fl-ai-chat: what main.cpp, lists.cpp, jobs.cpp, actions.cpp and window.cpp
// share: the state, the widgets and the functions one unit calls in another
//   main.cpp     the state, the model menu, the chat on screen, the controls,
//                attachments
//   lists.cpp    the chat and character lists
//   jobs.cpp     replies, pictures, sound and speech from the services
//   actions.cpp  the message menu, export and import
//   window.cpp   the window and its keys
#pragma once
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

namespace chatapp {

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
};
extern State S;

// the window and its widgets
extern Fl_Double_Window *g_win;
extern fld::Tabs *g_side;
extern Fl_Hold_Browser *g_chat_list, *g_char_list;
extern Fl_Choice *g_backend, *g_mode;
extern Fl_Input_Choice *g_model;
extern ChatView *g_view;
extern Fl_Text_Buffer *g_input_buf;
extern Fl_Text_Editor *g_input;
extern Fl_Box *g_attached, *g_status;
extern Fl_Button *g_send, *g_attach, *g_clear_files, *g_write_mine, *g_continue, *g_settings_b;
extern Fl_Group *g_bottom;
extern Fl_Input *g_search;
extern int g_bottom_h;  // the bottom's height, which grows with what is typed


// defined in one unit, used in another
BackendConfig *backend();
bool busy();
void set_status(const std::string &s);
std::string &chat_model();
std::string current_model();
void fetch_models();
void apply_models(void *);
std::string user_name();
void apply_people();
void show_chat();
void new_chat(const std::string &character = "");
void open_chat(const std::string &id);
void save();
void refresh_chat_list();
void refresh_char_list();
const CharInfo *selected_char();
void import_cards(const std::vector<std::string> &paths);
void import_dialog();
void edit_character(const CharInfo *ci);
void delete_character(const CharInfo *ci);
void delete_chat(int index);
void update_attached();
void update_controls();
void start(JobKind kind, int target, const Job &job);
void stop();
void send();
int last_index();
void regenerate(int i);
void continue_reply(int i);
void write_mine();
void read_aloud(int i);
void attach(const std::vector<std::string> &paths);
void attach_dialog();
void message_action(int i, ChatView::Action a, int arg);
void export_chat(const std::string &id);
void import_chats(const std::vector<std::string> &paths);
void import_dialog_chats();
void services();
void build(int W, int H);
int keys(int ev);
// the message input: Enter sends, ← and → go through the last reply's versions
Fl_Text_Editor *make_input_editor(int X, int Y, int W, int H);

} // namespace chatapp
