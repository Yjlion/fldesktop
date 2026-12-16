#include "chat_view.h"

#include <FL/Fl.H>
#include <FL/Fl_Image.H>
#include <FL/Fl_RGB_Image.H>
#include <FL/Fl_Window.H>
#include <FL/fl_draw.H>

#include <algorithm>
#include <cstring>

#include "fld/avatar.h"
#include "fld/i18n.h"
#include "fld/icons.h"
#include "fld/mime.h"
#include "fld/theme.h"
#include "fld/util.h"

using namespace aichat;

namespace {

const int kPad = 16, kGap = 8, kCardPad = 12, kMaxText = 880;

bool is_space(unsigned char c) { return c == ' ' || c == '\t'; }

// UTF-8 length of the character at s[i]
int u8len(unsigned char c) { return c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1; }

int font_for(unsigned style, unsigned base) {
  unsigned s = style | base;
  if (s & md::Code) return fld::mono_font();
  bool b = s & md::Bold, i = s & (md::Italic | md::Action);
  if (b && i) return FL_HELVETICA_BOLD_ITALIC;
  if (b) return FL_HELVETICA_BOLD;
  if (i) return FL_HELVETICA_ITALIC;
  return FL_HELVETICA;
}

Fl_Color code_bg() {
  const fld::Palette &p = fld::palette();
  return fl_color_average(p.bg, p.fg, 0.88f);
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
  clear_thumbs();
  delete avatar_round_;
  delete user_round_;
  delete avatar_big_;
}

void ChatView::clear_thumbs() {
  for (auto &t : thumbs_) delete t.second;
  thumbs_.clear();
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

int ChatView::avatar_size() const { return fld::ui_size(character_ ? 64 : 36); }

void ChatView::set_chat(Chat *c) {
  chat_ = c;
  open_thinking_.clear();
  busy_ = -1;
  hover_ = -1;
  refresh(true);
}

void ChatView::make_avatars() {
  delete avatar_round_;
  delete user_round_;
  delete avatar_big_;
  int s = avatar_size();
  avatar_round_ = avatar_ ? fld::avatar_image(avatar_, s, true) : nullptr;
  user_round_ = user_avatar_ ? fld::avatar_image(user_avatar_, s, true) : nullptr;
  avatar_big_ = avatar_ && character_ ? fld::avatar_image(avatar_, fld::ui_size(120), true) : nullptr;
}

void ChatView::set_people(const std::string &chr, const std::string &user, Fl_Image *avatar, Fl_Image *user_avatar,
                          bool character, const std::string &tagline) {
  chr_ = chr;
  user_ = user;
  avatar_ = avatar;
  user_avatar_ = user_avatar;
  character_ = character;
  tagline_ = tagline;
  make_avatars();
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

Fl_Image *ChatView::thumb(const std::string &path, int max_w, int max_h) {
  std::string key = path + "|" + std::to_string(max_w) + "x" + std::to_string(max_h);
  auto it = thumbs_.find(key);
  if (it != thumbs_.end()) return it->second;
  Fl_Image *t = nullptr;
  if (Fl_Image *img = fld::load_image(path)) {
    if (img->w() > 0 && img->h() > 0) {
      double s = std::min(1.0, std::min((double)max_w / img->w(), (double)max_h / img->h()));
      t = img->copy(std::max(1, (int)(img->w() * s)), std::max(1, (int)(img->h() * s)));
    }
    delete img;
  }
  thumbs_[key] = t;
  return t;
}

// ---- text ---------------------------------------------------------------------------

void ChatView::flow(Item &it, const md::Runs &runs, int x0, int width, int &y, int size, unsigned base,
                    Fl_Color color, bool dim) {
  const fld::Palette &p = fld::palette();
  int right = x0 + width;
  fl_font(font_for(0, base), size);
  int lh = fl_height() + 3;
  int x = x0;
  Fl_Color speech = fl_color_average(p.accent, p.fg, 0.7f);
  for (auto &r : runs) {
    unsigned st = r.style | base;
    int font = font_for(r.style, base), sz = (st & md::Code) ? std::max(8, size - 1) : size;
    Fl_Color c = color;
    if (st & md::Link)
      c = p.accent;
    else if (dim || (st & md::Action))
      c = p.fg_dim;
    else if (st & md::Speech)
      c = speech;
    unsigned deco = ((st & md::Link) ? Underline : 0) | ((st & md::Strike) ? Strike : 0);
    int link = -1;
    if (st & md::Link) {
      link = (int)it.links.size();
      it.links.push_back(r.url);
    }
    fl_font(font, sz);
    size_t i = 0;
    while (i < r.text.size()) {
      // a word with the spaces after it
      size_t j = i;
      while (j < r.text.size() && !is_space(r.text[j])) j++;
      while (j < r.text.size() && is_space(r.text[j])) j++;
      std::string word = r.text.substr(i, j - i);
      i = j;
      std::string bare = word;
      while (!bare.empty() && is_space(bare.back())) bare.pop_back();
      int ww = (int)fl_width(bare.c_str());
      if (x + ww > right && x > x0) {
        x = x0;
        y += lh;
        if (bare.empty()) continue; // spaces at the end of a line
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
        int hw = (int)fl_width(head.c_str());
        if (st & md::Code) it.boxes.push_back({x - 2, y, hw + 4, lh - 1, code_bg(), 3});
        it.spans.push_back({head, font, sz, c, x, y, hw, lh, deco});
        if (link >= 0) it.hits.push_back({x, y, hw, lh, OpenLink, link});
        bare = bare.substr(k);
        word = word.substr(k);
        x = x0;
        y += lh;
      }
      int full = (int)fl_width(word.c_str()), bw = (int)fl_width(bare.c_str());
      if (st & md::Code) it.boxes.push_back({x - 2, y, bw + 4, lh - 1, code_bg(), 3});
      it.spans.push_back({word, font, sz, c, x, y, (deco ? bw : full), lh, deco});
      if (link >= 0) it.hits.push_back({x, y, bw, lh, OpenLink, link});
      x += full;
    }
  }
  y += lh;
}

void ChatView::code_block(Item &it, const md::Block &b, int x0, int width, int &y) {
  const fld::Palette &p = fld::palette();
  int top = y, inner = width - 24;
  size_t box_at = it.boxes.size();
  // the bar above: the language and Copy
  fl_font(FL_HELVETICA, FL_NORMAL_SIZE - 2);
  int bar = fl_height() + 8;
  std::string lang = b.lang.empty() ? std::string(_("code")) : b.lang;
  it.spans.push_back({lang, FL_HELVETICA, FL_NORMAL_SIZE - 2, p.fg_dim, x0 + 12, y + 4, (int)fl_width(lang.c_str()),
                      bar - 8});
  std::string copy = _("Copy");
  int cw = (int)fl_width(copy.c_str());
  int idx = (int)it.codes.size();
  it.codes.push_back(fld::join(b.lines, "\n"));
  it.spans.push_back({copy, FL_HELVETICA, FL_NORMAL_SIZE - 2, p.accent, x0 + width - cw - 12, y + 4, cw, bar - 8});
  it.hits.push_back({x0 + width - cw - 18, y, cw + 12, bar, CopyCode, idx});
  y += bar;
  fl_font(fld::mono_font(), fld::mono_size());
  int lh = fl_height() + 1;
  y += 6;
  // long lines wrap at the box's edge
  for (auto &line : b.lines) {
    std::string rest = line;
    if (rest.empty()) {
      y += lh;
      continue;
    }
    while (!rest.empty()) {
      size_t k = 0;
      std::string head;
      while (k < rest.size()) {
        int n = u8len((unsigned char)rest[k]);
        if ((int)fl_width((head + rest.substr(k, n)).c_str()) > inner && !head.empty()) break;
        head += rest.substr(k, n);
        k += n;
      }
      it.spans.push_back(
          {head, fld::mono_font(), fld::mono_size(), p.fg, x0 + 12, y, (int)fl_width(head.c_str()), lh});
      rest = rest.substr(k);
      y += lh;
    }
  }
  y += 8;
  it.boxes.insert(it.boxes.begin() + box_at, Box{x0, top, width, y - top, code_bg(), 6});
  it.boxes.insert(it.boxes.begin() + box_at + 1,
                  Box{x0, top + bar, width, 1, fl_color_average(code_bg(), p.fg, 0.85f)});
  y += 6;
}

void ChatView::table(Item &it, const md::Block &b, int x0, int width, int &y) {
  const fld::Palette &p = fld::palette();
  size_t cols = b.align.size();
  if (!cols) return;
  // columns as wide as their text, narrowed to fit the width when needed
  std::vector<int> nat(cols, 40);
  for (size_t r = 0; r < b.rows.size(); r++)
    for (size_t c = 0; c < cols; c++) {
      fl_font(r == 0 ? FL_HELVETICA_BOLD : FL_HELVETICA, FL_NORMAL_SIZE);
      nat[c] = std::max(nat[c], (int)fl_width(md::plain(b.rows[r][c]).c_str()) + 20);
    }
  int sum = 0;
  for (int n : nat) sum += n;
  std::vector<int> cw = nat;
  if (sum > width)
    for (size_t c = 0; c < cols; c++) cw[c] = std::max(48, nat[c] * width / sum);
  int tw = 0;
  for (int n : cw) tw += n;
  Fl_Color line = fl_color_average(p.border, p.bg, 0.8f);
  int top = y;
  for (size_t r = 0; r < b.rows.size(); r++) {
    size_t box_at = it.boxes.size();
    int row_top = y, row_h = 0, cx = x0;
    for (size_t c = 0; c < cols; c++) {
      int cy = row_top + 5;
      size_t span_at = it.spans.size();
      flow(it, b.rows[r][c], cx + 10, cw[c] - 20, cy, FL_NORMAL_SIZE, r == 0 ? (unsigned)md::Bold : 0u, p.fg, false);
      // right and centred columns: move the cell's one line over
      if (b.align[c] != 'l' && it.spans.size() > span_at) {
        int lw = 0;
        bool one = true;
        for (size_t k = span_at; k < it.spans.size(); k++) {
          one = one && it.spans[k].y == it.spans[span_at].y;
          lw = std::max(lw, it.spans[k].x + it.spans[k].w - (cx + 10));
        }
        int shift = b.align[c] == 'r' ? cw[c] - 20 - lw : (cw[c] - 20 - lw) / 2;
        if (one && shift > 0)
          for (size_t k = span_at; k < it.spans.size(); k++) it.spans[k].x += shift;
      }
      row_h = std::max(row_h, cy - row_top + 3);
      cx += cw[c];
    }
    y = row_top + row_h;
    if (r == 0) it.boxes.insert(it.boxes.begin() + box_at, Box{x0, row_top, tw, row_h, code_bg()});
    it.boxes.push_back({x0, y - 1, tw, 1, line});
  }
  it.boxes.push_back({x0, top, tw, y - top, line, 0, false, true});
  int cx = x0;
  for (size_t c = 0; c + 1 < cols; c++) {
    cx += cw[c];
    it.boxes.push_back({cx, top, 1, y - top, line});
  }
  y += 8;
}

void ChatView::text(Item &it, const std::string &src, int x0, int width, int &y, Fl_Color color, bool dim) {
  const fld::Palette &p = fld::palette();
  int size = FL_NORMAL_SIZE + 1;
  for (auto &b : md::parse(src, character_)) {
    switch (b.kind) {
    case md::Kind::Blank:
      fl_font(FL_HELVETICA, size);
      y += fl_height() / 2;
      break;
    case md::Kind::Rule:
      y += 6;
      it.boxes.push_back({x0, y, width, 1, p.border});
      y += 8;
      break;
    case md::Kind::Code: code_block(it, b, x0, width, y); break;
    case md::Kind::Table: table(it, b, x0, width, y); break;
    case md::Kind::Heading: {
      int hs = size + std::max(0, 8 - 2 * b.level);
      y += b.level <= 2 ? 8 : 4;
      flow(it, b.runs, x0, width, y, hs, md::Bold, color, dim);
      if (b.level == 1) {
        it.boxes.push_back({x0, y, width, 1, p.border});
        y += 4;
      }
      y += 2;
      break;
    }
    case md::Kind::Quote: {
      int y0 = y, ind = 14 * b.level;
      flow(it, b.runs, x0 + ind, width - ind, y, size, 0, p.fg_dim, dim);
      for (int l = 0; l < b.level; l++)
        it.boxes.push_back({x0 + 2 + 14 * l, y0, 3, y - y0, fl_color_average(p.accent, p.bg, 0.5f), 1});
      break;
    }
    case md::Kind::Bullet:
    case md::Kind::Numbered:
    case md::Kind::Task: {
      int ind = 20 * b.level;
      fl_font(FL_HELVETICA, size);
      int lh = fl_height() + 3, tx = x0 + ind + 20;
      if (b.kind == md::Kind::Bullet) {
        const char *dot = b.level % 2 ? "\xe2\x97\xa6" : "\xe2\x80\xa2"; // ◦ •
        it.spans.push_back({dot, FL_HELVETICA, size, p.fg_dim, x0 + ind + 6, y, (int)fl_width(dot), lh});
      } else if (b.kind == md::Kind::Numbered) {
        int mw = (int)fl_width(b.marker.c_str());
        tx = x0 + ind + std::max(22, mw + 8);
        it.spans.push_back({b.marker, FL_HELVETICA, size, p.fg_dim, tx - mw - 6, y, mw, lh});
      } else {
        int bs = lh - 8;
        it.boxes.push_back({x0 + ind + 2, y + 4, bs, bs, b.checked ? p.accent : p.border, 3, false, !b.checked});
        if (b.checked)
          it.spans.push_back({"\xe2\x9c\x93", FL_HELVETICA_BOLD, size - 2, p.accent_fg, x0 + ind + 4, y + 1, bs, lh});
        tx = x0 + ind + bs + 10;
      }
      flow(it, b.runs, tx, x0 + width - tx, y, size, 0, b.checked ? p.fg_dim : color, dim);
      break;
    }
    case md::Kind::Paragraph: flow(it, b.runs, x0, width, y, size, dim ? (unsigned)md::Italic : 0u, color, dim); break;
    }
  }
}

// ---- messages -----------------------------------------------------------------------

void ChatView::hover_buttons(Item &it, const Message &m, int right, int y) {
  const fld::Palette &p = fld::palette();
  bool last = it.msg == (int)chat_->messages.size() - 1, user = m.role == "user";
  std::vector<std::pair<std::string, Action>> b;
  b.push_back({_("Copy"), Copy});
  b.push_back({_("Edit"), Edit});
  if (last && !user && it.msg != busy_) {
    b.push_back({_("Again"), Regenerate});
    if (!m.error && m.files.empty() && chat_->mode == Mode::Chat) b.push_back({_("Continue"), Continue});
  }
  b.push_back({_("Delete"), Delete});
  fl_font(FL_HELVETICA, FL_NORMAL_SIZE - 2);
  int bh = fl_height() + 6, x = right;
  for (auto i = b.rbegin(); i != b.rend(); ++i) {
    int bw = (int)fl_width(i->first.c_str()) + 14;
    x -= bw;
    it.boxes.push_back({x, y, bw, bh, p.bg, 4, true});
    it.boxes.push_back({x, y, bw, bh, p.border, 4, true, true});
    it.spans.push_back({i->first, FL_HELVETICA, FL_NORMAL_SIZE - 2, p.fg, x + 7, y + 3, bw - 14, bh - 6, 0, true});
    it.hits.push_back({x, y, bw, bh, i->second, 0, true});
    x -= 4;
  }
}

void ChatView::layout_header() {
  const fld::Palette &p = fld::palette();
  Item &it = header_;
  it = Item();
  it.msg = -1;
  int big = fld::ui_size(120), y = kPad + 8, cx = content_w() / 2;
  if (avatar_big_) it.pictures.push_back({cx - big / 2, y, big, big, avatar_big_});
  y += big + 10;
  fl_font(FL_HELVETICA_BOLD, FL_NORMAL_SIZE + 8);
  int nw = (int)fl_width(chr_.c_str());
  it.spans.push_back({chr_, FL_HELVETICA_BOLD, FL_NORMAL_SIZE + 8, p.fg, cx - nw / 2, y, nw, fl_height()});
  y += fl_height() + 4;
  if (!tagline_.empty()) {
    int tw = std::min(content_w() - 2 * kPad, 560);
    fl_font(FL_HELVETICA, FL_NORMAL_SIZE);
    // centred lines
    Item tmp;
    int ty = y;
    flow(tmp, md::parse_inline(tagline_), 0, tw, ty, FL_NORMAL_SIZE, 0, p.fg_dim, true);
    std::map<int, int> width_of;
    for (auto &s : tmp.spans) width_of[s.y] = std::max(width_of[s.y], s.x + s.w);
    for (auto &s : tmp.spans) {
      s.x += cx - width_of[s.y] / 2;
      it.spans.push_back(s);
    }
    y = ty;
  }
  y += 8;
  it.boxes.push_back({cx - 40, y, 80, 1, p.border});
  it.h = y + 8;
}

void ChatView::layout_item(Item &it) {
  const fld::Palette &p = fld::palette();
  const Message &m = chat_->messages[it.msg];
  int msg = it.msg;
  it = Item();
  it.msg = msg;
  int av = avatar_size();
  int cardx = kPad + av + 10, cardw = std::min(content_w() - cardx - kPad, kMaxText + 2 * kCardPad);
  if (cardw < 120) cardw = 120;
  int L = cardx + kCardPad, W = cardw - 2 * kCardPad;
  int y = kGap / 2;
  it.card_x = cardx;
  it.card_y = y;
  it.card_w = cardw;
  y += kCardPad - 2;
  bool user = m.role == "user";
  // who and when, and the buttons that show on hover
  std::string who = !m.name.empty() ? m.name
                    : user          ? (user_.empty() ? _("You") : user_)
                                    : (chr_.empty() ? _("Assistant") : chr_);
  fl_font(FL_HELVETICA_BOLD, FL_NORMAL_SIZE);
  int lh = fl_height();
  it.spans.push_back(
      {who, FL_HELVETICA_BOLD, FL_NORMAL_SIZE, user ? p.accent : p.fg, L, y, (int)fl_width(who.c_str()), lh});
  if (m.time) {
    std::string when = fld::format_time(m.time, time(nullptr) - m.time > 20 * 3600 ? "%b %d, %H:%M" : "%H:%M");
    int wx = L + (int)fl_width(who.c_str()) + 8;
    fl_font(FL_HELVETICA, FL_NORMAL_SIZE - 2);
    it.spans.push_back({when, FL_HELVETICA, FL_NORMAL_SIZE - 2, p.fg_dim, wx, y + 1, (int)fl_width(when.c_str()), lh});
  }
  if (it.msg != busy_) hover_buttons(it, m, L + W, y - 3);
  y += lh + 6;
  if (!m.reasoning.empty()) {
    bool open = open_thinking_.count(it.msg);
    std::string label = open ? _("\xe2\x96\xbe Thinking") : _("\xe2\x96\xb8 Thinking");
    fl_font(FL_HELVETICA_ITALIC, FL_NORMAL_SIZE - 1);
    int tw = (int)fl_width(label.c_str());
    it.spans.push_back({label, FL_HELVETICA_ITALIC, FL_NORMAL_SIZE - 1, p.fg_dim, L, y, tw, fl_height()});
    it.hits.push_back({L, y, tw, fl_height(), ToggleThinking, 0});
    y += fl_height() + 4;
    if (open) {
      int y0 = y;
      text(it, m.reasoning, L + 12, W - 12, y, p.fg_dim, true);
      it.boxes.push_back({L, y0, 2, y - y0, p.border});
      y += 6;
    }
  }
  std::string body = m.text;
  if (body.empty() && m.files.empty() && it.msg == busy_) body = "\xe2\x80\xa6"; // …
  if (!body.empty()) text(it, body, L, W, y, m.error ? p.danger : p.fg, false);
  // files: pictures as pictures, others as a button with their name
  if (!m.files.empty()) {
    y += 4;
    int pics = 0;
    for (auto &a : m.files) pics += a.kind == Kind::Image;
    // one picture large, several in a grid
    int pw = pics > 1 ? std::min(W, 256) : std::min(W, 512), ph = pics > 1 ? 256 : 512;
    int x = L, row_h = 0;
    for (size_t i = 0; i < m.files.size(); i++) {
      const Attachment &a = m.files[i];
      Fl_Image *img = a.kind == Kind::Image ? thumb(a.path, pw, ph) : nullptr;
      int fw, fh;
      std::string label;
      if (img) {
        fw = img->w();
        fh = img->h();
      } else {
        const char *glyph = a.kind == Kind::Audio   ? "\xe2\x96\xb6  "  // ▶
                            : a.kind == Kind::Image ? "\xe2\x96\xa3  " // ▣ (cannot be shown)
                                                    : "\xe2\x96\xa4  ";    // ▤
        label = glyph + a.name;
        fl_font(FL_HELVETICA, FL_NORMAL_SIZE);
        fw = std::min(W, (int)fl_width(label.c_str()) + 28);
        fh = fl_height() + 14;
      }
      if (x > L && x + fw > L + W) {
        x = L;
        y += row_h + kGap;
        row_h = 0;
      }
      if (img)
        it.pictures.push_back({x, y, fw, fh, img});
      else {
        it.boxes.push_back({x, y, fw, fh, p.bg, 6});
        it.boxes.push_back({x, y, fw, fh, p.border, 6, false, true});
        it.spans.push_back({label, FL_HELVETICA, FL_NORMAL_SIZE, p.fg, x + 14, y + 7, fw - 28, fh - 14});
      }
      it.hits.push_back({x, y, fw, fh, OpenFile, (int)i});
      x += fw + kGap;
      row_h = std::max(row_h, fh);
    }
    y += row_h + 4;
  }
  // ‹ 2/3 › between the versions of a reply; › on the last one makes a new one
  bool last_reply =
      !user && it.msg == (int)chat_->messages.size() - 1 && !m.error && it.msg != busy_ && chat_->mode == Mode::Chat;
  if (!user && (m.count() > 1 || last_reply)) {
    y += 2;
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
  y += kCardPad - 4;
  it.card_h = y - it.card_y;
  // the picture beside the card is at least as tall as the card
  it.h = std::max(y, it.card_y + av) + kGap / 2;
}

void ChatView::place() {
  int y = kGap;
  if (has_header_) y += header_.h;
  for (auto &it : items_) {
    it.y = y;
    y += it.h;
  }
  total_ = y + kGap;
  sync_scrollbar();
}

void ChatView::layout() {
  if (laid_w_ != w()) clear_thumbs();
  items_.clear();
  has_header_ = chat_ && character_ && !chr_.empty();
  if (has_header_) layout_header();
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
  // at the end it stays at the end (as the window gets its size, or a reply grows)
  int t = to_end_ || stick_ ? max_top : std::min(top(), max_top);
  sb_->value(t, view_h(), 0, std::max(total_, view_h()));
  sb_->linesize(40);
  to_end_ = false;
}

// ---- drawing --------------------------------------------------------------------------

void ChatView::draw_item(const Item &it, int iy) {
  const fld::Palette &p = fld::palette();
  bool hovered = it.msg >= 0 && it.msg == hover_;
  if (it.msg >= 0) {
    const Message &m = chat_->messages[it.msg];
    bool user = m.role == "user";
    // the card
    Fl_Color card = user ? fl_color_average(p.accent, p.bg, 0.10f) : fl_color_average(p.bg2, p.bg, 0.7f);
    if (m.error) card = fl_color_average(p.danger, p.bg, 0.10f);
    fl_color(card);
    fl_rounded_rectf(x() + it.card_x, iy + it.card_y, it.card_w, it.card_h, 8);
    fl_color(hovered ? fl_color_average(p.border, p.accent, 0.7f) : fl_color_average(p.border, p.bg, 0.6f));
    fl_rounded_rect(x() + it.card_x, iy + it.card_y, it.card_w, it.card_h, 8);
    if (it.msg == busy_) {
      fl_color(p.accent);
      fl_rectf(x() + it.card_x, iy + it.card_y + 8, 3, it.card_h - 16);
    }
    // who: their picture, or a circle with an initial
    int av = avatar_size(), ax = x() + kPad, ay = iy + it.card_y;
    Fl_RGB_Image *pic = user ? user_round_ : (m.role == "assistant" ? avatar_round_ : nullptr);
    if (pic)
      pic->draw(ax, ay);
    else {
      std::string who = !m.name.empty() ? m.name : user ? (user_.empty() ? _("You") : user_) : (chr_.empty() ? _("AI") : chr_);
      if (user)
        fld::draw_initial_avatar(ax, ay, av, who, who);
      else {
        fl_color(fl_color_average(p.fg_dim, p.bg, 0.6f));
        fl_pie(ax, ay, av, av, 0, 360);
        fl_color(p.bg);
        fl_font(FL_HELVETICA_BOLD, std::max(8, av / 2));
        std::string initial = who.substr(0, u8len((unsigned char)who[0]));
        fl_draw(initial.c_str(), ax, ay, av, av, FL_ALIGN_CENTER);
      }
    }
  }
  for (auto &b : it.boxes) {
    if (b.hover && !hovered) continue;
    fl_color(b.color);
    if (b.frame)
      b.radius ? fl_rounded_rect(x() + b.x, iy + b.y, b.w, b.h, b.radius) : fl_rect(x() + b.x, iy + b.y, b.w, b.h);
    else if (b.radius && b.w > 2 * b.radius && b.h > 2 * b.radius)
      fl_rounded_rectf(x() + b.x, iy + b.y, b.w, b.h, b.radius);
    else
      fl_rectf(x() + b.x, iy + b.y, b.w, b.h);
  }
  for (auto &pic : it.pictures) {
    pic.img->draw(x() + pic.x, iy + pic.y);
    if (it.msg >= 0) {
      fl_color(p.border);
      fl_rect(x() + pic.x, iy + pic.y, pic.w, pic.h);
    }
  }
  for (auto &s : it.spans) {
    if (s.hover && !hovered) continue;
    fl_font(s.font, s.size);
    fl_color(s.color);
    int base = iy + s.y + fl_height() - fl_descent();
    fl_draw(s.text.c_str(), x() + s.x, base);
    if (s.deco & Underline) fl_xyline(x() + s.x, base + 2, x() + s.x + s.w - 1);
    if (s.deco & Strike) fl_xyline(x() + s.x, base - fl_height() / 3, x() + s.x + s.w - 1);
  }
}

void ChatView::draw() {
  if (dirty_ || laid_w_ != w()) layout();
  if (to_end_) sync_scrollbar();
  const fld::Palette &p = fld::palette();
  fl_push_clip(x(), y(), content_w(), h());
  fl_color(p.bg);
  fl_rectf(x(), y(), content_w(), h());
  int oy = y() - top();
  if (has_header_ && oy + kGap + header_.h >= y()) draw_item(header_, oy + kGap);
  if (!chat_ || items_.empty()) {
    fl_color(p.fg_dim);
    fl_font(FL_HELVETICA, FL_NORMAL_SIZE + 1);
    int ty = has_header_ ? oy + kGap + header_.h : y() + 20;
    fl_draw(empty_.c_str(), x() + 40, ty, content_w() - 80, has_header_ ? 60 : h() - 40,
            FL_ALIGN_CENTER | FL_ALIGN_WRAP | (has_header_ ? FL_ALIGN_TOP : 0));
  }
  for (auto &it : items_) {
    int iy = oy + it.y;
    if (iy + it.h < y() || iy > y() + h()) continue;
    draw_item(it, iy);
  }
  fl_pop_clip();
  draw_child(*sb_);
}

// ---- events ---------------------------------------------------------------------------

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
  case FL_ENTER: return 1;
  case FL_LEAVE:
    if (hover_ != -1) {
      hover_ = -1;
      redraw();
    }
    window()->cursor(FL_CURSOR_DEFAULT);
    return 1;
  case FL_MOVE: {
    int msg = Fl::event_inside(sb_) ? -1 : message_at(Fl::event_x(), Fl::event_y());
    if (msg != hover_) {
      hover_ = msg;
      redraw();
    }
    bool over = false;
    int oy = y() - top();
    for (auto &it : items_)
      for (auto &h : it.hits)
        if ((!h.hover || it.msg == hover_) && Fl::event_inside(x() + h.x, oy + it.y + h.y, h.w, h.h)) over = true;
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
        if (h.hover && msg != hover_) continue;
        if (!Fl::event_inside(x() + h.x, oy + it.y + h.y, h.w, h.h)) continue;
        if (h.action == ToggleThinking) {
          if (!open_thinking_.erase(msg)) open_thinking_.insert(msg);
          stick_ = false;
          refresh_message(msg);
          return 1;
        }
        if (h.action == OpenLink) {
          if (h.arg >= 0 && h.arg < (int)it.links.size()) fld::open_path(it.links[h.arg]);
          return 1;
        }
        if (h.action == CopyCode) {
          if (h.arg >= 0 && h.arg < (int)it.codes.size()) {
            const std::string &c = it.codes[h.arg];
            Fl::copy(c.c_str(), (int)c.size(), 1);
            if (on_action) on_action(msg, Copied, 0);
          }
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
