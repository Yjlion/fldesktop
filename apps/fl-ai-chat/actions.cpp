// fl-ai-chat: the message menu, export and import
#include "chat_app.h"

using namespace aichat;
namespace chatapp {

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

} // namespace chatapp
