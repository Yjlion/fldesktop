// fl-ai-chat: the chat and character lists
#include "chat_app.h"

using namespace aichat;
namespace chatapp {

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

} // namespace chatapp
