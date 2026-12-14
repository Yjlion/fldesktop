// fl-ai-chat: the conversation, drawn as a scrolling list of messages with
// light Markdown (bold, italic, code, lists, headings), pictures, sound,
// the model's thinking (folded away), and arrows between a reply's versions.
#pragma once
#include <FL/Fl_Group.H>
#include <FL/Fl_Scrollbar.H>

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "types.h"

class Fl_Image;

class ChatView : public Fl_Group {
public:
  enum Action { Prev, Next, OpenFile, ToggleThinking, Menu };

  ChatView(int X, int Y, int W, int H);
  ~ChatView() override;

  void set_chat(aichat::Chat *c); // nullptr: the empty text
  // names and the character's picture (owned by the caller; nullptr: none)
  void set_people(const std::string &chr, const std::string &user, Fl_Image *avatar);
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
  struct Span {
    std::string text;
    int font, size;
    Fl_Color color;
    int x, y, w, h; // y: the baseline's line top, relative to the item
  };
  struct Box {
    int x, y, w, h;
    Fl_Color color;
  };
  struct Hit {
    int x, y, w, h;
    Action action;
    int arg;
  };
  struct Picture {
    int x, y, w, h;
    Fl_Image *img;
  };
  struct Item {
    int msg = 0, y = 0, h = 0;
    std::vector<Span> spans;
    std::vector<Box> boxes;
    std::vector<Hit> hits;
    std::vector<Picture> pictures;
  };

  aichat::Chat *chat_ = nullptr;
  std::string chr_, user_, empty_;
  Fl_Image *avatar_ = nullptr, *avatar_small_ = nullptr;
  std::vector<Item> items_;
  std::map<std::string, Fl_Image *> thumbs_;
  std::set<int> open_thinking_;
  Fl_Scrollbar *sb_;
  int total_ = 0, laid_w_ = -1, busy_ = -1;
  bool dirty_ = true, stick_ = true, to_end_ = false;

  int view_h() const { return h(); }
  int content_w() const;
  void layout();
  void layout_item(Item &it);
  void place();
  void text(Item &it, const std::string &md, int x0, int width, int &y, Fl_Color color, bool dim);
  Fl_Image *thumb(const std::string &path);
  void sync_scrollbar();
  int top() const;
  static void scroll_cb(Fl_Widget *, void *);
};
