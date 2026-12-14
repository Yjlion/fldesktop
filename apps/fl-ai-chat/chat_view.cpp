#include "chat_view.h"

#include <FL/Fl.H>
#include <FL/Fl_Image.H>
#include <FL/Fl_Window.H>
#include <FL/fl_draw.H>

#include <algorithm>
#include <cstring>

#include "fld/i18n.h"
#include "fld/icons.h"
#include "fld/theme.h"
#include "fld/util.h"

using namespace aichat;

namespace {

const int kPad = 14, kAvatar = 32, kThumb = 260, kGap = 6;

bool is_space(unsigned char c) { return c == ' ' || c == '\t'; }

// UTF-8 length of the character at s[i]
int u8len(unsigned char c) { return c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1; }

struct Piece {
  std::string text;
  int font;
  bool code;
};

// **bold**, *italic*, `code` in one line of text
std::vector<Piece> inline_pieces(const std::string &s, int base_font) {
  std::vector<Piece> out;
  bool bold = base_font == FL_HELVETICA_BOLD, italic = false, code = false;
  std::string cur;
  auto font = [&] {
    if (code) return fld::mono_font();
    if (bold && italic) return (int)FL_HELVETICA_BOLD_ITALIC;
    if (bold) return (int)FL_HELVETICA_BOLD;
    if (italic) return (int)FL_HELVETICA_ITALIC;
    return (int)FL_HELVETICA;
  };
  auto flush = [&] {
    if (!cur.empty()) out.push_back({cur, font(), code});
    cur.clear();
  };
  for (size_t i = 0; i < s.size(); i++) {
    char c = s[i];
    if (c == '`') {
      flush();
      code = !code;
      continue;
    }
    if (!code && c == '*' && i + 1 < s.size() && s[i + 1] == '*') {
      flush();
      bold = !bold;
      i++;
      continue;
    }
    // *an action* (not "2 * 3")
    if (!code && c == '*' && (italic || (i + 1 < s.size() && !is_space(s[i + 1])))) {
      flush();
      italic = !italic;
      continue;
    }
    cur += c;
  }
  flush();
  return out;
}

} // namespace

ChatView::ChatView(int X, int Y, int W, int H) : Fl_Group(X, Y, W, H) {
  int sw = Fl::scrollbar_size();
  sb_ = new Fl_Scrollbar(X + W - sw, Y, sw, H);
  sb_->type(FL_VERTICAL);
  sb_->callback(scroll_cb, this);
  sb_->linesize(40);
  end();
  box(FL_FLAT_BOX);
  color(fld::palette().bg);
  resizable(nullptr);
}

ChatView::~ChatView() {
  for (auto &t : thumbs_) delete t.second;
  delete avatar_small_;
}

void ChatView::scroll_cb(Fl_Widget *, void *d) {
  ChatView *v = (ChatView *)d;
  v->stick_ = v->sb_->value() >= v->total_ - v->view_h() - 4;
  v->redraw();
}

void ChatView::resize(int X, int Y, int W, int H) {
  Fl_Widget::resize(X, Y, W, H);
  int sw = Fl::scrollbar_size();
  sb_->resize(X + W - sw, Y, sw, H);
  dirty_ = true;
}

int ChatView::content_w() const { return w() - Fl::scrollbar_size(); }

void ChatView::set_chat(Chat *c) {
  chat_ = c;
  open_thinking_.clear();
  busy_ = -1;
  refresh(true);
}

void ChatView::set_people(const std::string &chr, const std::string &user, Fl_Image *avatar) {
  chr_ = chr;
  user_ = user;
  avatar_ = avatar;
  delete avatar_small_;
  avatar_small_ = avatar ? avatar->copy(kAvatar, kAvatar) : nullptr;
  dirty_ = true;
  redraw();
}

void ChatView::set_empty_text(const std::string &t) {
  empty_ = t;
  redraw();
}

void ChatView::refresh(bool to_end) {
  dirty_ = true;
  if (to_end) {
    to_end_ = true;
    stick_ = true;
  }
  redraw();
}

void ChatView::refresh_message(int i) {
  for (auto &it : items_)
    if (it.msg == i) {
      int old = it.h;
      layout_item(it);
      if (it.h != old) place();
      if (stick_) to_end_ = true;
      redraw();
      return;
    }
  refresh(stick_);
}

void ChatView::set_busy(int i) {
  busy_ = i;
  if (i >= 0)
    refresh_message(i);
  else
    refresh();
}

void ChatView::scroll_to_end() {
  to_end_ = true;
  stick_ = true;
  redraw();
}

Fl_Image *ChatView::thumb(const std::string &path) {
  auto it = thumbs_.find(path);
  if (it != thumbs_.end()) return it->second;
  Fl_Image *t = nullptr;
  if (Fl_Image *img = fld::load_image(path)) {
    if (img->w() > 0 && img->h() > 0) {
      double s = std::min(1.0, std::min((double)kThumb / img->w(), (double)kThumb / img->h()));
      t = img->copy(std::max(1, (int)(img->w() * s)), std::max(1, (int)(img->h() * s)));
    }
    delete img;
  }
  thumbs_[path] = t;
  return t;
}

void ChatView::text(Item &it, const std::string &md, int x0, int width, int &y, Fl_Color color, bool dim) {
  const fld::Palette &p = fld::palette();
  int size = FL_NORMAL_SIZE, right = x0 + width;
  Fl_Color code_bg = fl_color_average(p.bg, p.fg, 0.9f);
  bool in_code = false;
  int code_top = 0;
  std::vector<std::string> lines = fld::split(md, '\n', true);
  for (size_t li = 0; li < lines.size(); li++) {
    std::string line = lines[li];
    std::string t = fld::trim(line);
    if (fld::starts_with(t, "```")) {
      if (!in_code) {
        code_top = y;
        y += 4;
      } else {
        y += 4;
        it.boxes.push_back({x0, code_top, width, y - code_top, code_bg});
        y += 4;
      }
      in_code = !in_code;
      continue;
    }
    if (in_code) {
      fl_font(fld::mono_font(), fld::mono_size());
      int lh = fl_height();
      std::string s = line;
      for (size_t i; (i = s.find('\t')) != std::string::npos;) s.replace(i, 1, "    ");
      // long code lines are cut, not wrapped
      it.spans.push_back({s, fld::mono_font(), fld::mono_size(), color, x0 + 8, y, (int)fl_width(s.c_str()), lh});
      y += lh;
      continue;
    }
    if (t.empty()) {
      fl_font(FL_HELVETICA, size);
      y += fl_height() / 2;
      continue;
    }
    int indent = 0, fsize = size, base_font = dim ? FL_HELVETICA_ITALIC : FL_HELVETICA;
    Fl_Color c = color;
    std::string body = t, marker;
    if (t == "---" || t == "***" || t == "___") {
      it.boxes.push_back({x0, y + 6, width, 1, p.border});
      y += 13;
      continue;
    }
    size_t hashes = t.find_first_not_of('#');
    if (hashes > 0 && hashes <= 6 && hashes < t.size() && t[hashes] == ' ') {
      base_font = FL_HELVETICA_BOLD;
      fsize = size + std::max(0, 6 - 2 * (int)hashes);
      body = t.substr(hashes + 1);
      y += 4;
    } else if ((t[0] == '-' || t[0] == '*' || t[0] == '+') && t.size() > 1 && t[1] == ' ') {
      marker = "\xe2\x80\xa2"; // •
      indent = 18;
      body = t.substr(2);
    } else if (isdigit((unsigned char)t[0])) {
      size_t d = t.find_first_not_of("0123456789");
      if (d != std::string::npos && d + 1 < t.size() && (t[d] == '.' || t[d] == ')') && t[d + 1] == ' ') {
        marker = t.substr(0, d + 1);
        indent = 24;
        body = t.substr(d + 2);
      }
    } else if (t[0] == '>') {
      indent = 12;
      body = fld::trim(t.substr(1));
      c = p.fg_dim;
      base_font = FL_HELVETICA_ITALIC;
    }
    fl_font(base_font, fsize);
    int lh = fl_height();
    if (t[0] == '>') it.boxes.push_back({x0 + 2, y, 3, lh, p.border});
    if (!marker.empty()) {
      fl_font(FL_HELVETICA, fsize);
      it.spans.push_back({marker, FL_HELVETICA, fsize, p.fg_dim, x0 + 4, y, (int)fl_width(marker.c_str()), lh});
    }
    int x = x0 + indent, line_start = x;
    for (auto &pc : inline_pieces(body, base_font)) {
      int font = pc.font, sz = pc.code ? fld::mono_size() : fsize;
      fl_font(font, sz);
      // words with the space after them
      size_t i = 0;
      while (i < pc.text.size()) {
        size_t j = i;
        while (j < pc.text.size() && !is_space(pc.text[j])) j++;
        while (j < pc.text.size() && is_space(pc.text[j])) j++;
        std::string word = pc.text.substr(i, j - i);
        i = j;
        std::string bare = word;
        while (!bare.empty() && is_space(bare.back())) bare.pop_back();
        int ww = (int)fl_width(bare.c_str());
        if (x + ww > right && x > line_start) {
          x = line_start;
          y += lh;
        }
        // a word wider than the line is broken where it must be
        while ((int)fl_width(bare.c_str()) > right - x && bare.size() > 1) {
          size_t k = 0;
          std::string head;
          while (k < bare.size()) {
            int n = u8len((unsigned char)bare[k]);
            if ((int)fl_width((head + bare.substr(k, n)).c_str()) > right - x && !head.empty()) break;
            head += bare.substr(k, n);
            k += n;
          }
          it.spans.push_back({head, font, sz, c, x, y, (int)fl_width(head.c_str()), lh});
          if (pc.code) it.boxes.push_back({x - 1, y, (int)fl_width(head.c_str()) + 2, lh, code_bg});
          bare = bare.substr(k);
          word = word.substr(k);
          x = line_start;
          y += lh;
        }
        int full = (int)fl_width(word.c_str());
        if (pc.code) it.boxes.push_back({x - 1, y, (int)fl_width(bare.c_str()) + 2, lh, code_bg});
        it.spans.push_back({word, font, sz, c, x, y, full, lh});
        x += full;
      }
    }
    y += lh;
    if (hashes > 0 && hashes <= 6 && base_font == FL_HELVETICA_BOLD) y += 2;
  }
  if (in_code) { // an unclosed fence while it streams
    y += 4;
    it.boxes.push_back({x0, code_top, width, y - code_top, code_bg});
  }
}

void ChatView::layout_item(Item &it) {
  const fld::Palette &p = fld::palette();
  const Message &m = chat_->messages[it.msg];
  it.spans.clear();
  it.boxes.clear();
  it.hits.clear();
  it.pictures.clear();
  int L = kPad + kAvatar + 12, W = content_w() - L - kPad;
  if (W < 80) W = 80;
  int y = kPad;
  bool user = m.role == "user";
  // who and when
  std::string who = !m.name.empty() ? m.name
                    : user          ? (user_.empty() ? _("You") : user_)
                                    : (chr_.empty() ? _("Assistant") : chr_);
  fl_font(FL_HELVETICA_BOLD, FL_NORMAL_SIZE);
  int lh = fl_height();
  it.spans.push_back(
      {who, FL_HELVETICA_BOLD, FL_NORMAL_SIZE, user ? p.accent : p.fg, L, y, (int)fl_width(who.c_str()), lh});
  if (m.time) {
    std::string when = fld::format_time(m.time, "%H:%M");
    int wx = L + (int)fl_width(who.c_str()) + 8;
    fl_font(FL_HELVETICA, FL_NORMAL_SIZE - 2);
    it.spans.push_back({when, FL_HELVETICA, FL_NORMAL_SIZE - 2, p.fg_dim, wx, y + 2, (int)fl_width(when.c_str()), lh});
  }
  y += lh + 4;
  if (!m.reasoning.empty()) {
    bool open = open_thinking_.count(it.msg);
    std::string label = open ? _("\xe2\x96\xbe Thinking") : _("\xe2\x96\xb8 Thinking");
    fl_font(FL_HELVETICA_ITALIC, FL_NORMAL_SIZE - 1);
    int tw = (int)fl_width(label.c_str());
    it.spans.push_back({label, FL_HELVETICA_ITALIC, FL_NORMAL_SIZE - 1, p.fg_dim, L, y, tw, fl_height()});
    it.hits.push_back({L, y, tw, fl_height(), ToggleThinking, 0});
    y += fl_height() + 2;
    if (open) {
      int y0 = y;
      text(it, m.reasoning, L + 10, W - 10, y, p.fg_dim, true);
      it.boxes.push_back({L, y0, 2, y - y0, p.border});
      y += 6;
    }
  }
  std::string body = m.text;
  if (body.empty() && m.files.empty() && it.msg == busy_) body = "\xe2\x80\xa6"; // …
  if (!body.empty()) text(it, body, L, W, y, m.error ? p.danger : p.fg, false);
  // files: pictures as pictures, others as a button with their name
  if (!m.files.empty()) {
    y += kGap;
    int x = L, row_h = 0;
    for (size_t i = 0; i < m.files.size(); i++) {
      const Attachment &a = m.files[i];
      Fl_Image *img = a.kind == Kind::Image ? thumb(a.path) : nullptr;
      int fw, fh;
      std::string label;
      if (img) {
        fw = img->w();
        fh = img->h();
      } else {
        label = (a.kind == Kind::Audio ? "\xe2\x96\xb6  " : "") + a.name; // ▶
        fl_font(FL_HELVETICA, FL_NORMAL_SIZE);
        fw = std::min(W, (int)fl_width(label.c_str()) + 24);
        fh = fl_height() + 12;
      }
      if (x > L && x + fw > L + W) {
        x = L;
        y += row_h + kGap;
        row_h = 0;
      }
      if (img)
        it.pictures.push_back({x, y, fw, fh, img});
      else {
        it.boxes.push_back({x, y, fw, fh, p.bg2});
        it.spans.push_back({label, FL_HELVETICA, FL_NORMAL_SIZE, p.fg, x + 12, y + 6, fw - 24, fh - 12});
      }
      it.hits.push_back({x, y, fw, fh, OpenFile, (int)i});
      x += fw + kGap;
      row_h = std::max(row_h, fh);
    }
    y += row_h;
  }
  // ‹ 2/3 › between the versions of a reply; › on the last one makes a new one
  bool last_reply =
      !user && it.msg == (int)chat_->messages.size() - 1 && !m.error && it.msg != busy_ && chat_->mode == Mode::Chat;
  if (!user && (m.count() > 1 || last_reply)) {
    y += 4;
    fl_font(FL_HELVETICA, FL_NORMAL_SIZE);
    int bh = fl_height() + 4, bw = bh + 6;
    std::string n = std::to_string(m.current + 1) + "/" + std::to_string(m.count());
    int nx = L + bw + 4, nw = (int)fl_width(n.c_str());
    if (m.current > 0) {
      it.spans.push_back(
          {"\xe2\x80\xb9", FL_HELVETICA_BOLD, FL_NORMAL_SIZE + 4, p.fg_dim, L + bw / 2 - 3, y - 2, bw, bh});
      it.hits.push_back({L, y, bw, bh, Prev, 0});
    }
    it.spans.push_back({n, FL_HELVETICA, FL_NORMAL_SIZE, p.fg_dim, nx, y + 2, nw, bh});
    int rx = nx + nw + 4;
    if (m.current + 1 < m.count() || last_reply) {
      it.spans.push_back(
          {"\xe2\x80\xba", FL_HELVETICA_BOLD, FL_NORMAL_SIZE + 4, p.fg_dim, rx + bw / 2 - 3, y - 2, bw, bh});
      it.hits.push_back({rx, y, bw, bh, Next, 0});
    }
    y += bh;
  }
  it.h = y + kPad;
}

void ChatView::place() {
  int y = 0;
  for (auto &it : items_) {
    it.y = y;
    y += it.h;
  }
  total_ = y;
  sync_scrollbar();
}

void ChatView::layout() {
  items_.clear();
  if (chat_)
    for (int i = 0; i < (int)chat_->messages.size(); i++) {
      if (chat_->messages[i].role == "system") continue;
      Item it;
      it.msg = i;
      layout_item(it);
      items_.push_back(it);
    }
  place();
  laid_w_ = w();
  dirty_ = false;
}

int ChatView::top() const { return (int)sb_->value(); }

void ChatView::sync_scrollbar() {
  int max_top = std::max(0, total_ - view_h());
  int t = to_end_ ? max_top : std::min(top(), max_top);
  sb_->value(t, view_h(), 0, std::max(total_, view_h()));
  sb_->linesize(40);
  to_end_ = false;
}

void ChatView::draw() {
  if (dirty_ || laid_w_ != w()) layout();
  if (to_end_) sync_scrollbar();
  const fld::Palette &p = fld::palette();
  fl_push_clip(x(), y(), content_w(), h());
  fl_color(p.bg);
  fl_rectf(x(), y(), content_w(), h());
  if (!chat_ || items_.empty()) {
    fl_color(p.fg_dim);
    fl_font(FL_HELVETICA, FL_NORMAL_SIZE + 1);
    fl_draw(empty_.c_str(), x() + 40, y() + 20, content_w() - 80, h() - 40, FL_ALIGN_CENTER | FL_ALIGN_WRAP);
  }
  int oy = y() - top();
  for (auto &it : items_) {
    int iy = oy + it.y;
    if (iy + it.h < y() || iy > y() + h()) continue;
    const Message &m = chat_->messages[it.msg];
    if (m.role == "user") {
      fl_color(fl_color_average(p.bg, p.bg2, 0.4f));
      fl_rectf(x(), iy, content_w(), it.h);
    }
    // who: the character's picture, or a circle with an initial
    int ax = x() + kPad, ay = iy + kPad;
    if (m.role == "assistant" && avatar_small_)
      avatar_small_->draw(ax, ay);
    else {
      std::string who = m.role == "user" ? (user_.empty() ? "Y" : user_) : (chr_.empty() ? "A" : chr_);
      fl_color(m.role == "user" ? p.accent : fl_color_average(p.fg_dim, p.bg, 0.6f));
      fl_pie(ax, ay, kAvatar, kAvatar, 0, 360);
      fl_color(m.role == "user" ? p.accent_fg : p.bg);
      fl_font(FL_HELVETICA_BOLD, FL_NORMAL_SIZE + 2);
      std::string initial = who.substr(0, u8len((unsigned char)who[0]));
      fl_draw(initial.c_str(), ax, ay, kAvatar, kAvatar, FL_ALIGN_CENTER);
    }
    for (auto &b : it.boxes) {
      fl_color(b.color);
      fl_rectf(x() + b.x, iy + b.y, b.w, b.h);
    }
    for (auto &pic : it.pictures) {
      pic.img->draw(x() + pic.x, iy + pic.y);
      fl_color(p.border);
      fl_rect(x() + pic.x, iy + pic.y, pic.w, pic.h);
    }
    for (auto &s : it.spans) {
      fl_font(s.font, s.size);
      fl_color(s.color);
      fl_draw(s.text.c_str(), x() + s.x, iy + s.y + fl_height() - fl_descent());
    }
    if (it.msg == busy_) {
      fl_color(p.accent);
      fl_rectf(x() + 2, iy + 4, 3, it.h - 8);
    }
  }
  fl_pop_clip();
  draw_child(*sb_);
}

int ChatView::message_at(int ex, int ey) const {
  int oy = y() - top();
  for (auto &it : items_)
    if (ey >= oy + it.y && ey < oy + it.y + it.h && ex >= x() && ex < x() + content_w()) return it.msg;
  return -1;
}

int ChatView::handle(int e) {
  if (Fl_Group::handle(e) && Fl::event_inside(sb_)) return 1;
  switch (e) {
  case FL_MOUSEWHEEL:
    if (total_ > view_h()) {
      int t = std::max(0, std::min(total_ - view_h(), top() + Fl::event_dy() * 48));
      sb_->value(t, view_h(), 0, total_);
      stick_ = t >= total_ - view_h() - 4;
      redraw();
    }
    return 1;
  case FL_ENTER:
  case FL_LEAVE: return 1;
  case FL_MOVE: {
    bool over = false;
    int oy = y() - top();
    for (auto &it : items_)
      for (auto &h : it.hits)
        if (Fl::event_inside(x() + h.x, oy + it.y + h.y, h.w, h.h)) over = true;
    window()->cursor(over ? FL_CURSOR_HAND : FL_CURSOR_DEFAULT);
    return 1;
  }
  case FL_PUSH: {
    if (Fl::event_inside(sb_)) return 1;
    take_focus();
    int msg = message_at(Fl::event_x(), Fl::event_y());
    if (msg < 0) return 1;
    if (Fl::event_button() == FL_RIGHT_MOUSE) {
      if (on_action) on_action(msg, Menu, 0);
      return 1;
    }
    int oy = y() - top();
    for (auto &it : items_) {
      if (it.msg != msg) continue;
      for (auto &h : it.hits) {
        if (!Fl::event_inside(x() + h.x, oy + it.y + h.y, h.w, h.h)) continue;
        if (h.action == ToggleThinking) {
          if (!open_thinking_.erase(msg)) open_thinking_.insert(msg);
          stick_ = false;
          refresh_message(msg);
          return 1;
        }
        if (on_action) on_action(msg, h.action, h.arg);
        return 1;
      }
    }
    return 1;
  }
  case FL_FOCUS:
  case FL_UNFOCUS: return 1;
  case FL_KEYBOARD: {
    int k = Fl::event_key(), step = 0;
    if (k == FL_Page_Down)
      step = view_h() - 40;
    else if (k == FL_Page_Up)
      step = -(view_h() - 40);
    else if (k == FL_Down)
      step = 40;
    else if (k == FL_Up)
      step = -40;
    else if (k == FL_End)
      step = total_;
    else if (k == FL_Home)
      step = -total_;
    if (!step) return 0;
    int t = std::max(0, std::min(std::max(0, total_ - view_h()), top() + step));
    sb_->value(t, view_h(), 0, std::max(total_, view_h()));
    stick_ = t >= total_ - view_h() - 4;
    redraw();
    return 1;
  }
  }
  return 0;
}
