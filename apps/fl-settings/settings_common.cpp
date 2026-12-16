#include "settings_common.h"

#include <FL/Fl.H>
#include <FL/fl_ask.H>
#include <FL/fl_draw.H>
#include <algorithm>
#include <vector>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Light_Button.H>
#include <unistd.h>

#include "fld/i18n.h"
#include "fld/theme.h"
#include "fld/util.h"
#include "fld/widgets.h"
#include "settings_page.h"

namespace fld {

std::string settings_helper_path() {
  char buf[4096];
  ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
  if (n > 0) {
    buf[n] = 0;
    std::string local = dirname(buf) + "/fl-settings-helper";
    if (file_exists(local) && !starts_with(local, "/usr/")) return local;
  }
  return std::string(FLD_LIBEXECDIR) + "/fl-settings-helper";
}

Form::Form(Fl_Group *g, int x, int y, int w, int label_w) : g_(g), x_(x), y_(y), w_(w), label_w_(label_w) {}

Fl_Box *Form::heading(const char *text) {
  if (y_ > g_->y() + 70) y_ += 10;
  Fl_Box *b = new Fl_Box(x_, y_, w_, 26, text);
  b->labelfont(FL_HELVETICA_BOLD);
  b->labelsize(14);
  b->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT);
  y_ += 30;
  return b;
}

Fl_Box *Form::note(const char *text, int lines) {
  // as tall as the text wraps to: a fixed height let a longer translation or
  // a larger font run into the next row
  int size = ui_size(12), w = w_ - label_w_;
  fl_font(FL_HELVETICA, size);
  int mw = w - 6, mh = 0; // FLTK insets a label inside its box
  if (text) fl_measure(text, mw, mh, 0);
  int h = std::max(18 * lines, mh);
  Fl_Box *b = new Fl_Box(x_ + label_w_, y_, w, h + 2, text);
  b->labelsize(size);
  b->labelcolor(palette().fg_dim);
  b->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT | FL_ALIGN_TOP | FL_ALIGN_WRAP);
  y_ += h + 8;
  return b;
}

void Form::row(const char *label, int h, int &wx, int &wy, int &ww) {
  if (label && *label) {
    // copied: callers pass temporary strings (the About page's rows)
    Fl_Box *l = new Fl_Box(x_, y_, label_w_ - 10, h);
    l->copy_label(label);
    l->align(FL_ALIGN_INSIDE | FL_ALIGN_RIGHT);
    // a translation longer than the label column wraps, a size smaller if two
    // lines do not fit the row either
    const int lw = label_w_ - 10;
    fl_font(l->labelfont(), l->labelsize());
    if (fl_width(label) > lw) {
      l->align(l->align() | FL_ALIGN_WRAP);
      for (;;) {
        int mw = lw, mh = 0;
        fl_measure(label, mw, mh, 0);
        if (mh <= h || l->labelsize() <= 10) break;
        l->labelsize(l->labelsize() - 1);
        fl_font(l->labelfont(), l->labelsize());
      }
    }
  }
  wx = x_ + label_w_;
  wy = y_;
  ww = w_ - label_w_;
  y_ += h + 8;
}

namespace {
// moves everything inside `top` that starts at or below `bottom` down by `dy`,
// from `w`'s parent up to `top`, and makes those groups taller
void push_down(Fl_Group *top, Fl_Widget *w, int bottom, int dy) {
  while (w != top && w->parent()) {
    Fl_Group *p = w->parent();
    for (int i = 0; i < p->children(); i++) {
      Fl_Widget *c = p->child(i);
      if (c != w && c->y() >= bottom) c->resize(c->x(), c->y() + dy, c->w(), c->h());
    }
    int old_bottom = p->y() + p->h();
    // only the height: Fl_Group::resize would scale the children
    p->Fl_Widget::resize(p->x(), p->y(), p->w(), p->h() + dy);
    p->init_sizes();
    w = p;
    bottom = old_bottom;
  }
}

void collect_checks(Fl_Group *g, std::vector<Fl_Check_Button *> &out) {
  for (int i = 0; i < g->children(); i++) {
    Fl_Widget *c = g->child(i);
    if (auto *b = dynamic_cast<Fl_Check_Button *>(c)) out.push_back(b);
    else if (Fl_Group *cg = c->as_group()) collect_checks(cg, out);
  }
}
} // namespace

void wrap_check_labels(Fl_Group *page) {
  std::vector<Fl_Check_Button *> checks;
  collect_checks(page, checks);
  for (Fl_Check_Button *b : checks) {
    if (!b->label() || !*b->label() || (b->align() & FL_ALIGN_WRAP)) continue;
    fl_font(b->labelfont(), b->labelsize());
    const int box = b->h() < 30 ? b->h() : 26; // the check mark and its gap
    int text_w = b->w() - box - 4;
    if (text_w < 80 || fl_width(b->label()) <= text_w) continue;
    int mw = text_w, mh = 0;
    fl_measure(b->label(), mw, mh, 0);
    int new_h = std::max(b->h(), mh + 8);
    int dy = new_h - b->h();
    int bottom = b->y() + b->h();
    b->align(b->align() | FL_ALIGN_WRAP);
    b->resize(b->x(), b->y(), b->w(), new_h);
    if (dy > 0) push_down(page, b, bottom, dy);
  }
}

namespace {
void collect_buttons(Fl_Group *g, std::vector<Fl_Button *> &out) {
  for (int i = 0; i < g->children(); i++) {
    Fl_Widget *c = g->child(i);
    if (Fl_Group *cg = c->as_group()) collect_buttons(cg, out);
    else if (auto *b = dynamic_cast<Fl_Button *>(c))
      if (!dynamic_cast<Fl_Light_Button *>(b)) out.push_back(b);
  }
}
} // namespace

void fit_buttons(Fl_Group *page) {
  std::vector<Fl_Button *> buttons;
  collect_buttons(page, buttons);
  for (Fl_Button *b : buttons) {
    const char *l = b->label();
    if (!l || !*l || *l == '@' || b->image() || (b->align() & FL_ALIGN_WRAP)) continue;
    fl_font(b->labelfont(), b->labelsize());
    int need = (int)fl_width(l) + 16;
    if (need <= b->w()) continue;
    // as far as the parent's right edge or the next widget on the same row
    Fl_Group *p = b->parent();
    int limit = p->x() + p->w();
    for (int i = 0; i < p->children(); i++) {
      Fl_Widget *c = p->child(i);
      if (c == b || !c->visible() || c->x() < b->x() + b->w()) continue;
      if (c->y() < b->y() + b->h() && b->y() < c->y() + c->h()) limit = std::min(limit, c->x() - 6);
    }
    int nw = std::max(b->w(), std::min(need, limit - b->x()));
    b->resize(b->x(), b->y(), nw, b->h());
    while ((int)fl_width(l) + 12 > b->w() && b->labelsize() > 10) {
      b->labelsize(b->labelsize() - 1);
      fl_font(b->labelfont(), b->labelsize());
    }
  }
}

std::string wm_ini_path() { return fld_config_dir() + "/wm.ini"; }
std::string desktop_ini_path() { return fld_config_dir() + "/desktop.ini"; }
std::string panel_ini_path() { return fld_config_dir() + "/panel.ini"; }

void ConfigFile::save() {
  if (ini.save(path)) status(_("Saved"));
  else status_error(format(_("Could not save %s"), {path}));
}

namespace {
Fl_Box *g_status_bar;
std::string g_status_text;

void status_clear(void *) {
  if (!g_status_bar) return;
  g_status_bar->label(nullptr);
  g_status_bar->redraw();
}

void status_show(const std::string &msg, Fl_Color c, double secs) {
  if (!g_status_bar) return;
  Fl::remove_timeout(status_clear);
  g_status_text = escape_at(msg);
  // one line: line breaks of messages from programs become spaces
  for (char &ch : g_status_text) if (ch == '\n') ch = ' ';
  g_status_bar->label(g_status_text.c_str());
  g_status_bar->labelcolor(c);
  g_status_bar->tooltip(g_status_text.c_str());
  g_status_bar->redraw();
  if (secs > 0) Fl::add_timeout(secs, status_clear);
}
} // namespace

void set_status_bar(Fl_Box *b) { g_status_bar = b; }
void status(const std::string &msg) { status_show(msg, palette().fg_dim, 3); }
void status_busy(const std::string &msg) { status_show(msg, palette().fg, 0); }
void status_error(const std::string &msg) {
  if (!g_status_bar) {
    fl_alert("%s", msg.c_str());
    return;
  }
  status_show(msg, palette().danger, 12);
  fl_beep();
}

void save_wm(ConfigFile &f) {
  f.save();
  reload_wm();
}

void reset_keys(ConfigFile &f, const ConfigKeys &keys) {
  f.ini.load(f.path);
  for (auto &k : keys) f.ini.remove(k.first, k.second);
  if (f.path == wm_ini_path()) save_wm(f);
  else f.save();
}

namespace {
struct ResetData {
  ConfigFile *file;
  ConfigKeys keys;
  std::function<void()> done;
};
} // namespace

Fl_Button *reset_page_button(int x, int y, std::vector<std::pair<std::string, ConfigKeys>> files) {
  // the ConfigFiles live as long as the button (the page)
  struct Files { std::vector<std::pair<ConfigFile, ConfigKeys>> list; };
  Files *fs = new Files;
  for (auto &f : files) fs->list.emplace_back(ConfigFile(f.first), f.second);
  ConfigFile *first = &fs->list.front().first;
  ConfigKeys first_keys = fs->list.front().second;
  return reset_button(x, y, *first, first_keys, [fs] {
    for (size_t i = 1; i < fs->list.size(); i++) reset_keys(fs->list[i].first, fs->list[i].second);
    // later, outside the button's callback: the page (and the button) are deleted
    Fl::add_timeout(0, [](void *) { reload_current_page(); });
  });
}

Fl_Button *reset_button(int x, int y, ConfigFile &f, ConfigKeys keys, std::function<void()> done) {
  const char *l = _("Reset to Defaults");
  fl_font(FL_HELVETICA, FL_NORMAL_SIZE);
  Fl_Button *b = new Fl_Button(x, y, std::max(120, (int)fl_width(l) + 24), 30, l);
  b->tooltip(_("Use the default values for the settings on this page"));
  ResetData *d = new ResetData{&f, std::move(keys), std::move(done)};
  b->callback([](Fl_Widget *, void *p) {
    ResetData *d = (ResetData *)p;
    if (fl_choice("%s", _("Cancel"), _("Reset"), nullptr, _("Use the default values for the settings on this page?")) != 1) return;
    reset_keys(*d->file, d->keys);
    if (d->done) d->done();
  }, d);
  return b;
}

Fl_Group *page_group(int x, int y, int w, int h, const char *title, int &content_y) {
  Fl_Group *g = new Fl_Group(x, y, w, h);
  g->box(FL_FLAT_BOX);
  g->color(palette().bg2);
  Fl_Box *t = new Fl_Box(x + 24, y + 14, w - 48, 34, _(title));
  t->labelfont(FL_HELVETICA_BOLD);
  t->labelsize(20);
  t->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT);
  content_y = y + 60;
  g->resizable(nullptr); // rows keep their size when the window grows
  return g;
}

const PageInfo *resolve_page(const std::string &id) {
  const PageInfo *page = nullptr, *parent = nullptr;
  for (auto &p : all_pages())
    if (p.id == id) page = &p;
  if (page && !page->merged_into.empty())
    for (auto &p : all_pages())
      if (p.id == page->merged_into) parent = &p;
  return parent ? parent : page;
}

bool page_in_sidebar(const PageInfo &p) { return resolve_page(p.id) == &p; }

Fl_Group *tab_group(int x, int y, int w, int h, int &content_y) {
  Fl_Group *g = new Fl_Group(x, y, w, h);
  g->box(FL_FLAT_BOX);
  g->color(palette().bg2);
  content_y = y + 12;
  g->resizable(nullptr);
  return g;
}

} // namespace fld
