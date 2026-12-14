// fl-youtube: videos as a scrolling grid of cards: the thumbnail with the
// length on it, the title, the channel, the views and how long ago.
#pragma once
#include <FL/Fl_Group.H>
#include <FL/Fl_Scrollbar.H>

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "yt_util.h"

class Fl_Image;

class VideoGrid : public Fl_Group {
public:
  VideoGrid(int X, int Y, int W, int H);
  ~VideoGrid() override;

  // more: a "Show more" button at the end; keep_place: the same videos and
  // more after them ("Show more"), so the grid stays where it was
  void set(const std::vector<yt::Video> &videos, bool more = false, bool keep_place = false);
  const std::vector<yt::Video> &videos() const { return videos_; }
  // shown in place of the grid when there are no videos (loading, nothing found)
  void message(const std::string &m);
  // a thumbnail arrived: drawn the next time (the image is not owned)
  void thumbs_changed();

  std::function<Fl_Image *(const yt::Video &)> thumb_for; // nullptr while it is fetched
  std::function<void(int index)> on_open;
  std::function<void(int index)> on_menu;
  std::function<void()> on_more;

  int handle(int e) override;
  void draw() override;
  void resize(int X, int Y, int W, int H) override;

private:
  std::vector<yt::Video> videos_;
  std::map<std::string, Fl_Image *> scaled_; // id → the thumbnail at the card's size
  std::map<std::string, Fl_Image *> source_; // what scaled_ was made from
  std::string message_;
  bool more_ = false;
  int cols_ = 1, card_w_ = 300, card_h_ = 260, thumb_h_ = 168, total_ = 0, hover_ = -1, focus_ = -1;
  Fl_Scrollbar *sb_;

  void layout();
  int view_h() const { return h(); }
  int top() const;
  int index_at(int ex, int ey) const;
  bool more_at(int ex, int ey) const;
  void card_xy(int i, int &cx, int &cy) const;
  void scroll_to(int t);
  void show_index(int i);
  void clear_scaled();
  static void scroll_cb(Fl_Widget *, void *);
};
