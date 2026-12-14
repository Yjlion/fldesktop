// fl-ai-chat: the conversation, drawn as a scrolling list of message cards
// with Markdown (markdown.h: emphasis, code blocks, lists, tables, links),
// pictures shown in the chat, sound, the model's thinking (folded away),
// arrows between a reply's versions and buttons that show on hover. In a
// character chat it starts with the character's picture and name, and
// "speech" and *actions* are coloured as in role-play clients.
#pragma once
#include <FL/Fl_Group.H>
#include <FL/Fl_Scrollbar.H>

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "markdown.h"
#include "types.h"

class Fl_Image;
class Fl_RGB_Image;

class ChatView : public Fl_Group {
public:
  enum Action {
    Prev,
    Next,
    OpenFile,
    ToggleThinking,
    Menu,
    Copy,
    Edit,
    Regenerate,
    Delete,
    Continue,
    Copied, // a code block was copied (to say so)
    OpenLink,
    CopyCode,
  };

  ChatView(int X, int Y, int W, int H);
  ~ChatView() override;

  void set_chat(aichat::Chat *c); // nullptr: the empty text
  // names and pictures (owned by the caller; nullptr: a coloured initial).
  // A character chat has bigger pictures, a header and role-play colours.
  void set_people(const std::string &chr, const std::string &user, Fl_Image *avatar, Fl_Image *user_avatar,
                  bool character, const std::string &tagline = "");
  void set_empty_text(const std::string &t);
  void refresh(bool to_end = false); // after the chat changed
  void refresh_message(int i);       // one message grew (a streamed reply)
  void set_busy(int i);              // the message being written (-1: none)
  void scroll_to_end();
  // the message under the pointer (-1: none)
  int message_at(int ex, int ey) const;

  std::function<void(int msg, Action a, int arg)> on_action;

  int handle(int e) override;
  void draw() override;
  void resize(int X, int Y, int W, int H) override;

private:
  enum Deco { Underline = 1, Strike = 2 };
  struct Span {
    std::string text;
    int font, size;
    Fl_Color color;
    int x, y, w, h; // y: the line's top, relative to the item
    unsigned deco = 0;
    bool hover = false; // drawn only while the pointer is on the message
  };
  struct Box {
    int x, y, w, h;
    Fl_Color color;
    int radius = 0;
    bool hover = false;
    bool frame = false; // an outline, not filled
  };
  struct Hit {
    int x, y, w, h;
    Action action;
    int arg;
    bool hover = false;
  };
  struct Picture {
    int x, y, w, h;
    Fl_Image *img;
  };
  struct Item {
    int msg = 0, y = 0, h = 0;
    int card_x = 0, card_y = 0, card_w = 0, card_h = 0;
    std::vector<Span> spans;
    std::vector<Box> boxes;
    std::vector<Hit> hits;
    std::vector<Picture> pictures;
    std::vector<std::string> links, codes;
  };

  aichat::Chat *chat_ = nullptr;
  std::string chr_, user_, empty_, tagline_;
  bool character_ = false;
  Fl_Image *avatar_ = nullptr, *user_avatar_ = nullptr;
  Fl_RGB_Image *avatar_round_ = nullptr, *user_round_ = nullptr, *avatar_big_ = nullptr;
  std::vector<Item> items_;
  Item header_;
  bool has_header_ = false;
  std::map<std::string, Fl_Image *> thumbs_;
  std::set<int> open_thinking_;
  Fl_Scrollbar *sb_;
  int total_ = 0, laid_w_ = -1, busy_ = -1, hover_ = -1;
  bool dirty_ = true, stick_ = true, to_end_ = false;

  int view_h() const { return h(); }
  int content_w() const;
  int avatar_size() const;
  void make_avatars();
  void layout();
  void layout_header();
  void layout_item(Item &it);
  void place();
  // Markdown in [x0, x0 + width] from y down; y ends below it
  void text(Item &it, const std::string &md, int x0, int width, int &y, Fl_Color color, bool dim);
  void flow(Item &it, const aichat::md::Runs &runs, int x0, int width, int &y, int size, unsigned base,
            Fl_Color color, bool dim);
  void table(Item &it, const aichat::md::Block &b, int x0, int width, int &y);
  void code_block(Item &it, const aichat::md::Block &b, int x0, int width, int &y);
  void hover_buttons(Item &it, const aichat::Message &m, int right, int y);
  Fl_Image *thumb(const std::string &path, int max_w, int max_h);
  void draw_item(const Item &it, int iy);
  void sync_scrollbar();
  int top() const;
  void clear_thumbs();
  static void scroll_cb(Fl_Widget *, void *);
};
