// fl-media-player: the playlist sidebar
#include "fld/i18n.h"
#include "player_app.h"


// ---- playlist sidebar ---------------------------------------------------------------------

static std::vector<std::string> g_list_labels;

static std::string item_name(const Player::Item &it) {
  if (!it.title.empty()) return it.title;
  if (video::is_url(it.location)) return it.location;
  return fld::basename(it.location);
}

void fill_playlist() {
  if (!g_list) return;
  const auto &pl = g_player->playlist();
  int top = g_list->topline();
  g_list->clear();
  for (size_t i = 0; i < pl.size(); i++) {
    std::string name = (int)i == g_player->current() && !g_player->track_title().empty()
                           ? (g_player->artist().empty() ? g_player->track_title()
                                                         : g_player->artist() + " – " + g_player->track_title())
                           : item_name(pl[i]);
    std::string len = pl[i].length > 0 ? video::format_time(pl[i].length) : "";
    std::string line = std::string((int)i == g_player->current() ? "@b" : "") + std::to_string(i + 1) + ". " + name +
                       "\t@r" + len;
    g_list->add(line.c_str());
  }
  if (pl.empty()) g_list->add(_("@iDrop files here or press + to add"));
  g_list->topline(std::max(1, std::min(top, g_list->size())));
  if (g_player->current() >= 0) g_list->select(g_player->current() + 1);
}

void update_order_buttons() {
  g_shuffle_btn->value(g_player->shuffle());
  g_shuffle_btn->tooltip(g_player->shuffle() ? _("Shuffle: on") : _("Shuffle: off"));
  static const char *rep[] = {N_("Repeat: off"), N_("Repeat: all"), N_("Repeat: one")};
  media::Repeat r = g_player->repeat();
  g_repeat_btn->value(r != media::Repeat::Off);
  g_repeat_btn->tooltip(_(rep[(int)r]));
  set_icon(g_repeat_btn, "media-playlist-repeat",
           r == media::Repeat::One ? "1" : _("Rep"));
  g_shuffle_btn->redraw();
  g_repeat_btn->redraw();
}

void set_shuffle(bool on) {
  g_player->set_shuffle(on);
  S.shuffle = on;
  save_settings();
  update_order_buttons();
  update_mpris();
}

void set_repeat(media::Repeat r) {
  g_player->set_repeat(r);
  S.repeat = (int)r;
  save_settings();
  update_order_buttons();
  update_mpris();
}

void toggle_playlist() {
  S.playlist = !S.playlist;
  save_settings();
  g_list_btn->value(S.playlist);
  layout();
}

void save_playlist() {
  std::string dir = fld::user_dir("MUSIC");
  if (dir.empty() || !fld::is_dir(dir)) dir = fld::home_dir();
  Fl_File_Chooser fc((dir + "/Playlist.m3u").c_str(), "M3U playlist (*.{m3u,m3u8})\tPLS playlist (*.pls)",
                     Fl_File_Chooser::CREATE, _("Save Playlist"));
  fc.show();
  while (fc.shown()) Fl::wait();
  if (!fc.value()) return;
  std::string path = fc.value();
  if (!media::is_playlist(path)) path += ".m3u";
  std::string err;
  if (g_player->save_playlist(path, err)) g_surface->show_message(fld::format(_("Saved %s"), {fld::basename(path)}));
  else fl_alert("%s", err.c_str());
}

void playlist_menu(int mx, int my) {
  int sel = g_list->value() - 1;
  bool have = sel >= 0 && sel < g_player->count();
  Fl_Menu_Item m[] = {
      {_("Play"), 0, nullptr, (void *)1, have ? 0 : FL_MENU_INACTIVE},
      {_("Remove"), FL_Delete, nullptr, (void *)2, have ? 0 : FL_MENU_INACTIVE},
      {_("Move Up"), 0, nullptr, (void *)3, have && sel > 0 ? 0 : FL_MENU_INACTIVE},
      {_("Move Down"), 0, nullptr, (void *)4, (have && sel + 1 < g_player->count() ? 0 : FL_MENU_INACTIVE) | FL_MENU_DIVIDER},
      {_("Add Files…"), 0, nullptr, (void *)5},
      {_("Open Playlist…"), 0, nullptr, (void *)6},
      {_("Save Playlist…"), 0, nullptr, (void *)7, g_player->count() ? 0 : FL_MENU_INACTIVE},
      {_("Clear"), 0, nullptr, (void *)8, g_player->count() ? 0 : FL_MENU_INACTIVE},
      {nullptr}};
  const Fl_Menu_Item *r = m->popup(mx, my);
  if (!r) return;
  switch ((long)r->user_data()) {
    case 1: g_player->play_index(sel); break;
    case 2: g_player->remove(sel); break;
    case 3: g_player->move(sel, sel - 1); g_list->select(sel); break;
    case 4: g_player->move(sel, sel + 1); g_list->select(sel + 2); break;
    case 5: open_dialog(true); break;
    case 6: open_dialog(false); break;
    case 7: save_playlist(); break;
    case 8: g_player->clear(); break;
  }
}

class PlaylistBrowser : public Fl_Hold_Browser {
public:
  using Fl_Hold_Browser::Fl_Hold_Browser;
  int handle(int e) override {
    if (e == FL_PUSH && Fl::event_button() == FL_RIGHT_MOUSE) {
      int line = find_index(Fl::event_y());
      if (line > 0) select(line);
      playlist_menu(Fl::event_x(), Fl::event_y());
      return 1;
    }
    if (e == FL_KEYBOARD && Fl::event_key() == FL_Delete && value() > 0) {
      g_player->remove(value() - 1);
      return 1;
    }
    if (e == FL_KEYBOARD && (Fl::event_key() == FL_Enter || Fl::event_key() == FL_KP_Enter) && value() > 0) {
      g_player->play_index(value() - 1);
      return 1;
    }
    // drop files onto the list: add them
    if (e == FL_DND_ENTER || e == FL_DND_DRAG || e == FL_DND_RELEASE) return 1;
    if (e == FL_PASTE) {
      char cwd[4096];
      auto files = video::parse_uri_list(std::string(Fl::event_text(), Fl::event_length()),
                                         getcwd(cwd, sizeof cwd) ? cwd : "/");
      open_files(files, true);
      return 1;
    }
    return Fl_Hold_Browser::handle(e);
  }
  int find_index(int y) {
    void *it = find_item(y);
    return it ? lineno(it) : 0;
  }
};

Fl_Hold_Browser *make_playlist_browser(int X, int Y, int W, int H) { return new PlaylistBrowser(X, Y, W, H); }
