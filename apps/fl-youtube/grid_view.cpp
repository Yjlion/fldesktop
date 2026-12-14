#include "grid_view.h"

#include <FL/Fl.H>
#include <FL/Fl_Image.H>
#include <FL/Fl_Window.H>
#include <FL/fl_draw.H>

#include <algorithm>
#include <ctime>

#include "fld/i18n.h"
#include "fld/text.h"
#include "fld/theme.h"
#include "fld/widgets.h"

namespace {
const int kPad = 16, kGap = 16, kMinCard = 240, kMaxCard = 360, kMoreH = 44;
}

VideoGrid::VideoGrid(int X, int Y, int W, int H) : Fl_Group(X, Y, W, H) {
  int sw = Fl::scrollbar_size();
  sb_ = new Fl_Scrollbar(X + W - sw, Y, sw, H);
  sb_->type(FL_VERTICAL);
  sb_->callback(scroll_cb, this);
  end();
  box(FL_FLAT_BOX);
  color(fld::palette().bg);
  resizable(nullptr);
  layout();
}

VideoGrid::~VideoGrid() { clear_scaled(); }

void VideoGrid::clear_scaled() {
  for (auto &s : scaled_) delete s.second;
  scaled_.clear();
  source_.clear();
}

void VideoGrid::scroll_cb(Fl_Widget *, void *d) { ((VideoGrid *)d)->redraw(); }

void VideoGrid::set(const std::vector<yt::Video> &videos, bool more, bool keep_place) {
  int was = keep_place ? top() : 0;
  if (!keep_place || focus_ >= (int)videos.size()) focus_ = -1;
  videos_ = videos;
  more_ = more;
  message_.clear();
  hover_ = -1;
  if (!keep_place) clear_scaled();
  layout();
  scroll_to(was);
  redraw();
}

void VideoGrid::message(const std::string &m) {
  message_ = m;
  redraw();
}

void VideoGrid::thumbs_changed() { redraw(); }

void VideoGrid::resize(int X, int Y, int W, int H) {
  Fl_Widget::resize(X, Y, W, H);
  int sw = Fl::scrollbar_size();
  sb_->resize(X + W - sw, Y, sw, H);
  int old = card_w_;
  layout();
  if (old != card_w_) clear_scaled();
}

void VideoGrid::layout() {
  int avail = w() - Fl::scrollbar_size() - 2 * kPad;
  cols_ = std::max(1, (avail + kGap) / (kMinCard + kGap));
  card_w_ = std::min(kMaxCard, (avail - (cols_ - 1) * kGap) / cols_);
  if (card_w_ < 120) card_w_ = std::max(120, avail);
  thumb_h_ = card_w_ * 9 / 16;
  fl_font(FL_HELVETICA_BOLD, FL_NORMAL_SIZE + 1);
  int lh = fl_height();
  fl_font(FL_HELVETICA, FL_NORMAL_SIZE - 1);
  card_h_ = thumb_h_ + 8 + 2 * lh + 4 + 2 * fl_height() + 10;
  int rows = ((int)videos_.size() + cols_ - 1) / cols_;
  total_ = kPad + rows * (card_h_ + kGap) + (more_ ? kMoreH + kGap : 0) + kPad;
  int max_top = std::max(0, total_ - view_h());
  sb_->value(std::min(top(), max_top), view_h(), 0, std::max(total_, view_h()));
  sb_->linesize(60);
}

int VideoGrid::top() const { return (int)sb_->value(); }

void VideoGrid::scroll_to(int t) {
  t = std::max(0, std::min(t, std::max(0, total_ - view_h())));
  sb_->value(t, view_h(), 0, std::max(total_, view_h()));
  redraw();
}

void VideoGrid::card_xy(int i, int &cx, int &cy) const {
  int avail = w() - Fl::scrollbar_size();
  int used = cols_ * card_w_ + (cols_ - 1) * kGap;
  int left = x() + std::max(kPad, (avail - used) / 2);
  cx = left + (i % cols_) * (card_w_ + kGap);
  cy = y() + kPad + (i / cols_) * (card_h_ + kGap) - top();
}

int VideoGrid::index_at(int ex, int ey) const {
  for (int i = 0; i < (int)videos_.size(); i++) {
    int cx, cy;
    card_xy(i, cx, cy);
    if (ex >= cx && ex < cx + card_w_ && ey >= cy && ey < cy + card_h_) return i;
  }
  return -1;
}

bool VideoGrid::more_at(int ex, int ey) const {
  if (!more_) return false;
  int rows = ((int)videos_.size() + cols_ - 1) / cols_;
  int my = y() + kPad + rows * (card_h_ + kGap) - top();
  int cx = x() + (w() - Fl::scrollbar_size()) / 2 - 100;
  return ex >= cx && ex < cx + 200 && ey >= my && ey < my + kMoreH;
}

void VideoGrid::show_index(int i) {
  if (i < 0 || i >= (int)videos_.size()) return;
  int cx, cy;
  card_xy(i, cx, cy);
  int rel = cy - y();
  if (rel < 0)
    scroll_to(top() + rel - kPad);
  else if (rel + card_h_ > view_h())
    scroll_to(top() + rel + card_h_ - view_h() + kPad);
}

void VideoGrid::draw() {
  const fld::Palette &p = fld::palette();
  int cw = w() - Fl::scrollbar_size();
  fl_push_clip(x(), y(), cw, h());
  fl_color(p.bg);
  fl_rectf(x(), y(), cw, h());
  if (videos_.empty()) {
    fl_color(p.fg_dim);
    fl_font(FL_HELVETICA, FL_NORMAL_SIZE + 1);
    fl_draw(message_.c_str(), x() + 40, y() + 20, cw - 80, h() - 40, FL_ALIGN_CENTER | FL_ALIGN_WRAP);
  }
  time_t now = time(nullptr);
  for (int i = 0; i < (int)videos_.size(); i++) {
    int cx, cy;
    card_xy(i, cx, cy);
    if (cy + card_h_ < y() || cy > y() + h()) continue;
    const yt::Video &v = videos_[i];
    if (i == hover_ || i == focus_) {
      fl_color(fl_color_average(p.bg2, p.bg, 0.6f));
      fl_rounded_rectf(cx - 6, cy - 6, card_w_ + 12, card_h_ + 6, 10);
    }
    if (i == focus_ && Fl::focus() == this) fld::draw_focus_ring(cx - 6, cy - 6, card_w_ + 12, card_h_ + 6, 10);
    // the thumbnail, cut to 16:9 (the small ones are already)
    Fl_Image *src = thumb_for && !v.is_playlist ? thumb_for(v) : nullptr;
    Fl_Image *img = nullptr;
    if (src) {
      auto it = scaled_.find(v.id);
      if (it != scaled_.end() && source_[v.id] == src)
        img = it->second;
      else {
        if (it != scaled_.end()) delete it->second;
        double s = std::max((double)card_w_ / src->w(), (double)thumb_h_ / src->h());
        img = src->copy(std::max(1, (int)(src->w() * s + 0.5)), std::max(1, (int)(src->h() * s + 0.5)));
        scaled_[v.id] = img;
        source_[v.id] = src;
      }
    }
    if (img) {
      fl_push_clip(cx, cy, card_w_, thumb_h_);
      img->draw(cx + (card_w_ - img->w()) / 2, cy + (thumb_h_ - img->h()) / 2);
      fl_pop_clip();
    } else {
      fl_color(fl_color_average(p.fg, p.bg, 0.12f));
      fl_rounded_rectf(cx, cy, card_w_, thumb_h_, 8);
      fl_color(p.fg_dim);
      fl_font(FL_HELVETICA, FL_NORMAL_SIZE + 6);
      const char *glyph = v.is_playlist ? "\xe2\x98\xb0" : "\xe2\x96\xb6"; // ☰ ▶
      fl_draw(glyph, cx, cy, card_w_, thumb_h_, FL_ALIGN_CENTER);
    }
    // the length, or LIVE, on the thumbnail
    std::string badge = v.live         ? std::string(_("LIVE"))
                        : v.upcoming   ? std::string(_("Upcoming"))
                        : v.is_playlist ? std::string(_("Playlist or channel"))
                                        : yt::format_duration(v.duration);
    if (!badge.empty()) {
      fl_font(FL_HELVETICA_BOLD, FL_NORMAL_SIZE - 2);
      int bw = (int)fl_width(badge.c_str()) + 10, bh = fl_height() + 2;
      int bx = cx + card_w_ - bw - 6, by = cy + thumb_h_ - bh - 6;
      fl_color(v.live ? fl_rgb_color(0xc6, 0x28, 0x28) : fl_rgb_color(0x10, 0x10, 0x10));
      fl_rounded_rectf(bx, by, bw, bh, 4);
      fl_color(FL_WHITE);
      fl_draw(badge.c_str(), bx, by, bw, bh, FL_ALIGN_CENTER);
    }
    // the title in two lines, then the channel and the views and age
    int ty = cy + thumb_h_ + 8;
    fl_font(FL_HELVETICA_BOLD, FL_NORMAL_SIZE + 1);
    int lh = fl_height();
    fl_color(p.fg);
    auto lines = fld::wrap_label(v.title, card_w_, 2);
    for (auto &l : lines) {
      fl_draw(fld::escape_at(l).c_str(), cx, ty + lh - fl_descent());
      ty += lh;
    }
    if (lines.size() < 2) ty += lh;
    ty += 4;
    fl_font(FL_HELVETICA, FL_NORMAL_SIZE - 1);
    int sh = fl_height();
    fl_color(p.fg_dim);
    fl_draw(fld::ellipsize(v.channel, card_w_).c_str(), cx, ty + sh - fl_descent());
    ty += sh;
    std::string meta = yt::format_views(v.views);
    std::string age = yt::format_age(now, v.published);
    if (!age.empty()) meta += (meta.empty() ? "" : " \xc2\xb7 ") + age;
    fl_draw(fld::ellipsize(meta, card_w_).c_str(), cx, ty + sh - fl_descent());
  }
  if (more_ && !videos_.empty()) {
    int rows = ((int)videos_.size() + cols_ - 1) / cols_;
    int my = y() + kPad + rows * (card_h_ + kGap) - top();
    int bx = x() + cw / 2 - 100;
    fl_color(p.bg2);
    fl_rounded_rectf(bx, my, 200, kMoreH - 8, 6);
    fl_color(p.border);
    fl_rounded_rect(bx, my, 200, kMoreH - 8, 6);
    fl_color(p.fg);
    fl_font(FL_HELVETICA, FL_NORMAL_SIZE);
    fl_draw(_("Show more"), bx, my, 200, kMoreH - 8, FL_ALIGN_CENTER);
  }
  fl_pop_clip();
  draw_child(*sb_);
}

int VideoGrid::handle(int e) {
  if (Fl_Group::handle(e) && Fl::event_inside(sb_)) return 1;
  switch (e) {
  case FL_MOUSEWHEEL:
    scroll_to(top() + Fl::event_dy() * 60);
    return 1;
  case FL_ENTER: return 1;
  case FL_LEAVE:
    if (hover_ != -1) {
      hover_ = -1;
      redraw();
    }
    window()->cursor(FL_CURSOR_DEFAULT);
    return 1;
  case FL_MOVE: {
    int i = Fl::event_inside(sb_) ? -1 : index_at(Fl::event_x(), Fl::event_y());
    if (i != hover_) {
      hover_ = i;
      redraw();
    }
    window()->cursor(i >= 0 || more_at(Fl::event_x(), Fl::event_y()) ? FL_CURSOR_HAND : FL_CURSOR_DEFAULT);
    return 1;
  }
  case FL_PUSH: {
    if (Fl::event_inside(sb_)) return 1;
    take_focus();
    if (more_at(Fl::event_x(), Fl::event_y())) {
      if (on_more) on_more();
      return 1;
    }
    int i = index_at(Fl::event_x(), Fl::event_y());
    if (i < 0) return 1;
    focus_ = i;
    redraw();
    if (Fl::event_button() == FL_RIGHT_MOUSE) {
      if (on_menu) on_menu(i);
    } else if (on_open) {
      on_open(i);
    }
    return 1;
  }
  case FL_FOCUS:
  case FL_UNFOCUS: redraw(); return 1;
  case FL_KEYBOARD: {
    int k = Fl::event_key(), n = (int)videos_.size();
    if (!n) return 0;
    int f = focus_ < 0 ? 0 : focus_;
    if (k == FL_Right) f = std::min(n - 1, focus_ < 0 ? 0 : f + 1);
    else if (k == FL_Left) f = std::max(0, f - 1);
    else if (k == FL_Down) f = std::min(n - 1, focus_ < 0 ? 0 : f + cols_);
    else if (k == FL_Up) f = std::max(0, f - cols_);
    else if (k == FL_Home) f = 0;
    else if (k == FL_End) f = n - 1;
    else if (k == FL_Page_Down) {
      scroll_to(top() + view_h() - 40);
      return 1;
    } else if (k == FL_Page_Up) {
      scroll_to(top() - view_h() + 40);
      return 1;
    } else if ((k == FL_Enter || k == FL_KP_Enter) && focus_ >= 0) {
      if (on_open) on_open(focus_);
      return 1;
    } else if (k == FL_Menu && focus_ >= 0) {
      if (on_menu) on_menu(focus_);
      return 1;
    } else
      return 0;
    focus_ = f;
    show_index(f);
    redraw();
    return 1;
  }
  }
  return 0;
}
