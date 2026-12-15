// fl-ai-chat: the window and its keys
#include "chat_app.h"

using namespace aichat;
namespace chatapp {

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
  g_input = make_input_editor(bx, by + 26, iw, BOT - 6 - 26 - 30);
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

} // namespace chatapp
