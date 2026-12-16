// fl-settings: the fldesktop settings center
#include "fld/i18n.h"
#include <FL/Fl.H>
#include <FL/Fl_Tabs.H>
#include <FL/Fl_Browser_.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Hold_Browser.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Scroll.H>
#include <FL/Fl_Spinner.H>
#include <FL/Fl_Text_Display.H>
#include <FL/Fl_Valuator.H>
#include <FL/fl_draw.H>

#include <algorithm>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "fld/desktop_entry.h"
#include "fld/icons.h"
#include "fld/theme.h"
#include "fld/util.h"
#include "fld/widgets.h"
#include "fld/window_size.h"
#include "settings_common.h"
#include "settings_page.h"
#include "settings_cli.h"
#include "settings_search.h"

static Fl_Double_Window *g_win;
static Fl_Input *g_search;
static Fl_Hold_Browser *g_list;
class ContentArea;
static ContentArea *g_content;
static std::map<std::string, Fl_Group *> g_created;
// the size a page needs: its widgets' extent, or (height) a minimum for pages
// whose list or tabs stretch to fill the window
static std::map<Fl_Group *, int> g_page_min_h, g_page_min_w;
static const int kMinPageH = 380; // pages are not laid out smaller
static const int kMinPageW = 530; // the narrowest the pages are made for
static std::string g_current;

struct Entry {
  bool header = false;
  std::string page_id;     // compiled-in page
  std::string desktop_id;  // external settings program
  std::string label;
  std::string focus;       // a setting on the page to point at (search results)
  std::vector<std::string> icons; // the icon's names, the first found
};
static std::vector<Entry> g_entries;
static std::vector<fld::DesktopEntry> g_external;

static const char *kCategories[] = {N_("Personal"), N_("Hardware"), N_("Network"), N_("System")};

// the search index in the user's language: the generated table holds the
// labels as they are in the source (the msgids)
static const std::vector<settings_search::Item> &translated_index() {
  static std::vector<settings_search::Item> items;
  static std::vector<std::string> texts;
  if (items.empty()) {
    auto &src = settings_search::index();
    texts.reserve(src.size());
    for (auto &it : src) texts.push_back(settings_search::clean_label(_(it.label)));
    for (size_t i = 0; i < src.size(); i++) items.push_back({src[i].page, texts[i].c_str()});
  }
  return items;
}

static bool matches(const std::string &text, const std::string &q) {
  return fld::lower(text).find(q) != std::string::npos;
}

// The selected line's single-colour icon (lock, battery, speaker) in the
// accent's text colour: in the usual dark ink it vanished into the accent.
static void update_icons() {
  int sel = g_list->value();
  for (size_t i = 0; i < g_entries.size(); i++) {
    const Entry &e = g_entries[i];
    if (e.icons.empty()) continue;
    int line = (int)i + 1;
    g_list->icon(line, line == sel ? fld::ui_icon_first(e.icons, 16, fld::palette().accent_fg)
                                   : fld::ui_icon_first(e.icons, 16));
  }
}

static void rebuild_list() {
  std::string q = fld::lower(fld::trim(g_search->value()));
  g_entries.clear();
  g_list->clear();
  auto add_header = [](const std::string &t) {
    Entry e;
    e.header = true;
    e.label = t;
    g_entries.push_back(e);
    // 13 px bold in the dimmed text colour: readable, still set apart from the pages
    g_list->add(("@b@C" + std::to_string((unsigned)fld::palette().fg_dim) + fld::escape_at(t)).c_str());
  };
  for (const char *cat : kCategories) {
    bool any = false;
    for (auto &p : fld::all_pages()) {
      if (p.category != cat || !fld::page_in_sidebar(p)) continue;
      if (!q.empty() && !matches(p.title, q) && !matches(p.keywords, q) && !matches(p.id, q)) continue;
      if (!any) { add_header(_(cat)); any = true; }
      Entry e;
      e.page_id = p.id;
      e.label = p.title;
      e.icons = {p.icon, "preferences-system"};
      g_entries.push_back(e);
      g_list->add(("  " + fld::escape_at(p.title)).c_str());
      g_list->icon(g_list->size(), fld::ui_icon_first({p.icon, "preferences-system"}, 16));
    }
  }
  // single settings on all pages: "Tap to click — Mouse & Touchpad"
  if (!q.empty()) {
    bool first = true;
    for (auto &h : settings_search::search(q, translated_index(), 12)) {
      const fld::PageInfo *pi = nullptr;
      for (auto &p : fld::all_pages())
        if (p.id == h.page) pi = &p;
      if (!pi) continue; // a page this build does not have
      if (first) add_header(_("Settings"));
      first = false;
      Entry e;
      e.page_id = h.page;
      e.focus = h.label;
      e.label = h.label;
      e.icons = {pi->icon, "preferences-system"};
      g_entries.push_back(e);
      g_list->add(("  " + fld::escape_at(h.label) + "  — " + fld::escape_at(pi->title)).c_str());
      g_list->icon(g_list->size(), fld::ui_icon_first({pi->icon, "preferences-system"}, 16));
    }
  }
  bool any = false;
  for (auto &d : g_external) {
    if (!q.empty() && !matches(d.name, q) && !matches(d.comment, q)) continue;
    if (!any) { add_header(_("More")); any = true; }
    Entry e;
    e.desktop_id = d.id;
    e.label = d.name;
    e.icons = {d.icon, "preferences-system"};
    g_entries.push_back(e);
    g_list->add(("  " + fld::escape_at(d.name)).c_str());
    g_list->icon(g_list->size(), fld::ui_icon_first({d.icon, "preferences-system"}, 16));
  }
  // pages this build left out, and the library each needed: dimmed, so it is
  // clear why a page is missing (a search shows the ones it matches)
  bool any_skipped = false;
  for (auto &s : fld::skipped_pages()) {
    if (!q.empty() && !matches(s.first, q)) continue;
    if (!any_skipped) { add_header(_("Not in This Build")); any_skipped = true; }
    Entry e;
    e.label = s.first;
    g_entries.push_back(e);
    std::string line = fld::format(_("%s (needs %s)"), {s.first, s.second});
    g_list->add(("  @i@C" + std::to_string((unsigned)fld::palette().fg_dim) + fld::escape_at(line)).c_str());
  }
  for (size_t i = 0; i < g_entries.size(); i++)
    if (g_entries[i].page_id == g_current) g_list->value((int)i + 1);
  // selecting scrolls the line into view, which could hide the heading
  // above it ("Personal" above "Appearance"): start from the top unless
  // that would leave the selected line out of sight
  int sel = g_list->value();
  g_list->topline(1);
  if (sel > 0 && !g_list->displayed(sel)) g_list->middleline(sel);
  update_icons();
}

// The page area scrolls: pages keep the height their widgets need and a
// scroll bar appears when the window is shorter (small screens).
class ContentArea : public Fl_Scroll {
public:
  ContentArea(int X, int Y, int W, int H) : Fl_Scroll(X, Y, W, H) { type(Fl_Scroll::BOTH); }
  // The wheel scrolls the page, unless it is over a list or another widget
  // that scrolls itself. (FLTK would hand it to any widget of the page that
  // takes it, wherever that is.)
  int handle(int e) override {
    if (e == FL_MOUSEWHEEL && Fl::event_dy() && scrollbar.visible()) {
      Fl_Widget *w = scrolls_itself(this);
      if (w && w->handle(FL_MOUSEWHEEL)) return 1;
      int top = std::max(0, std::min(yposition() + Fl::event_dy() * 48, (int)scrollbar.maximum()));
      scroll_to(xposition(), top);
      scrollbar.value(top);
      return 1;
    }
    return Fl_Scroll::handle(e);
  }
  // the widget under the mouse that scrolls on its own, if any
  Fl_Widget *scrolls_itself(Fl_Group *g) {
    for (int i = g->children(); i--;) {
      Fl_Widget *c = g->child(i);
      if (c == &scrollbar || c == &hscrollbar || !c->visible() || !Fl::event_inside(c)) continue;
      if (dynamic_cast<Fl_Browser_ *>(c) || dynamic_cast<Fl_Text_Display *>(c) || dynamic_cast<Fl_Valuator *>(c) ||
          dynamic_cast<Fl_Scroll *>(c) || dynamic_cast<Fl_Spinner *>(c))
        return c;
      if (Fl_Group *cg = c->as_group())
        if (Fl_Widget *w = scrolls_itself(cg)) return w;
    }
    return nullptr;
  }
  static int page_h(Fl_Group *g, int H) {
    auto it = g_page_min_h.find(g);
    return std::max(H, it == g_page_min_h.end() ? H : it->second);
  }
  static int min_w(Fl_Group *g) {
    auto it = g_page_min_w.find(g);
    return it == g_page_min_w.end() ? kMinPageW : it->second;
  }
  // places one page: at least the visible size and the page's own minimum;
  // scroll bars take their room when it is more
  void place(Fl_Group *g) {
    int sb = Fl::scrollbar_size();
    int ph = page_h(g, h());
    bool need_v = ph > h();
    bool need_h = min_w(g) > w() - (need_v ? sb : 0);
    if (need_h) {
      ph = page_h(g, h() - sb);
      need_v = ph > h() - sb;
    }
    int pw = std::max(w() - (need_v ? sb : 0), min_w(g));
    g->resize(x() - xposition(), y() - yposition(), pw, ph);
  }
  void resize(int X, int Y, int W, int H) override {
    int top = yposition(), left = xposition();
    // moves the pages along and places the scroll bars; the pages are sized here
    Fl_Scroll::resize(X, Y, W, H);
    int maxtop = 0, maxleft = 0;
    for (int i = 0; i < children(); i++) {
      Fl_Widget *c = child(i);
      if (c == &scrollbar || c == &hscrollbar) continue;
      place((Fl_Group *)c);
      if (c->visible()) {
        maxtop = std::max(0, c->h() - H);
        maxleft = std::max(0, c->w() - W);
      }
    }
    // keep the scroll position when it still fits
    scroll_to(std::min(left, maxleft), std::min(top, maxtop));
    redraw();
  }
};

// how far the widgets inside g reach (right and bottom), relative to x0, y0
static void content_extent(Fl_Group *g, int x0, int y0, int &right, int &bottom) {
  for (int i = 0; i < g->children(); i++) {
    Fl_Widget *c = g->child(i);
    if (!c->visible()) continue;
    // groups are as large as the page: what counts is inside them (a
    // scrolling group, the wallpaper gallery, holds more than it shows)
    Fl_Group *cg = c->as_group();
    if (cg && !dynamic_cast<Fl_Scroll *>(cg) && cg->children()) {
      content_extent(cg, x0, y0, right, bottom);
      continue;
    }
    right = std::max(right, c->x() + c->w() - x0);
    bottom = std::max(bottom, c->y() + c->h() - y0);
  }
}

// a page whose inner group stretches a widget (a list, tabs) fills the window
static bool fills_window(Fl_Group *g) {
  for (int i = 0; i < g->children(); i++)
    if (Fl_Group *cg = g->child(i)->as_group())
      if (cg->resizable() && cg->resizable() != cg) return true;
  return false;
}

// whether g stretches a widget to its size (a list, a view) rather than
// keeping its rows in place
static bool stretches(Fl_Group *g) {
  Fl_Widget *r = g->resizable();
  if (!r || r == g) return false;
  Fl_Group *rg = r->as_group();
  return !rg || dynamic_cast<Fl_Scroll *>(rg) || stretches(rg);
}

// The bottom of the tallest form tab in a page with tabs (Input: Keyboard,
// Mouse...), hidden tabs too: the page is at least that tall, so a short
// window scrolls to the rows below instead of cutting them off. Tabs that
// stretch a list fit any height and do not count.
static void form_tabs_bottom(Fl_Group *g, int y0, int &bottom) {
  for (int i = 0; i < g->children(); i++) {
    Fl_Group *cg = g->child(i)->as_group();
    if (!cg) continue;
    if (dynamic_cast<Fl_Tabs *>(g)) {
      if (stretches(cg)) continue;
      int r = 0;
      content_extent(cg, cg->x(), y0, r, bottom);
    } else {
      form_tabs_bottom(cg, y0, bottom);
    }
  }
}

// shows the tab of `w` in every Fl_Tabs it is in
static void select_tabs_of(Fl_Widget *w) {
  for (Fl_Widget *c = w; c && c->parent(); c = c->parent())
    if (Fl_Tabs *t = dynamic_cast<Fl_Tabs *>(c->parent())) t->value(c);
}

// the tab labelled `title` in a page
static Fl_Widget *find_tab(Fl_Group *g, const std::string &title) {
  for (int i = 0; i < g->children(); i++) {
    Fl_Widget *c = g->child(i);
    if (dynamic_cast<Fl_Tabs *>(g) && c->label() && title == c->label()) return c;
    if (Fl_Group *cg = c->as_group())
      if (Fl_Widget *w = find_tab(cg, title)) return w;
  }
  return nullptr;
}

static void show_page(const std::string &asked) {
  const fld::PageInfo *info = fld::resolve_page(asked);
  if (!info) return;
  const std::string id = info->id;
  std::string tab; // the merged page's tab
  if (id != asked)
    for (auto &p : fld::all_pages()) if (p.id == asked) tab = p.title;
  for (auto &kv : g_created) kv.second->hide();
  Fl_Group *g;
  auto it = g_created.find(id);
  g_content->scroll_to(0, 0);
  if (it == g_created.end()) {
    // laid out for the visible size (not less than the minimum), then
    // measured: form pages need their rows' extent, list pages stretch and
    // scroll only below the minimum
    int cw = std::max(kMinPageW, g_content->w() - Fl::scrollbar_size());
    g_content->begin();
    g = info->create(g_content->x(), g_content->y(), cw, std::max(kMinPageH, g_content->h()));
    g_content->end();
    fld::wrap_check_labels(g);
    fld::fit_buttons(g);
    g_created[id] = g;
    int right = 0, bottom = 0;
    content_extent(g, g->x(), g->y(), right, bottom);
    int tabs_bottom = 0;
    form_tabs_bottom(g, g->y(), tabs_bottom);
    g_page_min_h[g] = fills_window(g) ? std::max(kMinPageH, tabs_bottom + 16) : std::max(kMinPageH, bottom + 16);
    g_page_min_w[g] = std::max(kMinPageW, std::min(right + 12, 1400));
  } else {
    g = it->second;
  }
  g->show();
  if (!tab.empty())
    if (Fl_Widget *t = find_tab(g, tab)) select_tabs_of(t);
  g_content->place(g);
  g_current = id;
  std::string title = fld::format(_("%s – Settings"), {info->title});
  g_win->copy_label(title.c_str());
  int line = g_list->value();
  bool on_result = line >= 1 && line <= (int)g_entries.size() && g_entries[(size_t)line - 1].page_id == id;
  if (!on_result)
    for (size_t i = 0; i < g_entries.size(); i++)
      if (g_entries[i].page_id == id && g_entries[i].focus.empty()) {
        g_list->value((int)i + 1);
        break;
      }
  update_icons();
  g_win->redraw();
}

// the label of the tab shown in g (the first Fl_Tabs found), "" without tabs
static std::string shown_tab(Fl_Group *g) {
  for (int i = 0; i < g->children(); i++) {
    Fl_Widget *c = g->child(i);
    if (Fl_Tabs *t = dynamic_cast<Fl_Tabs *>(c)) return t->value() && t->value()->label() ? t->value()->label() : "";
    if (Fl_Group *cg = c->as_group()) {
      std::string s = shown_tab(cg);
      if (!s.empty()) return s;
    }
  }
  return "";
}

namespace fld {
void reload_current_page() {
  auto it = g_created.find(g_current);
  if (it == g_created.end()) return;
  Fl_Group *g = it->second;
  std::string tab = shown_tab(g);
  g_content->remove(g);
  g_page_min_h.erase(g);
  g_page_min_w.erase(g);
  g_created.erase(it);
  Fl::delete_widget(g);
  show_page(g_current);
  auto now = g_created.find(g_current);
  if (!tab.empty() && now != g_created.end())
    if (Fl_Widget *t = find_tab(now->second, tab)) {
      select_tabs_of(t);
      now->second->redraw();
    }
}
} // namespace fld

// ---- pointing at a setting found by the search ------------------------------------

static Fl_Widget *g_flash;
static Fl_Color g_flash_label;
static int g_flash_count;

static Fl_Widget *find_label(Fl_Group *g, const std::string &want) {
  for (int i = 0; i < g->children(); i++) {
    Fl_Widget *c = g->child(i);
    if (c->label() && settings_search::normalize(c->label()) == want) return c;
    if (Fl_Group *cg = c->as_group())
      if (Fl_Widget *w = find_label(cg, want)) return w;
  }
  return nullptr;
}

static void flash_tick(void *) {
  if (!g_flash) return;
  bool on = g_flash_count % 2 == 0;
  g_flash->labelcolor(on ? fld::palette().accent : g_flash_label);
  g_flash->redraw_label();
  g_flash->redraw();
  if (++g_flash_count < 6) Fl::repeat_timeout(0.3, flash_tick);
  else {
    g_flash->labelcolor(g_flash_label);
    g_flash->redraw_label();
    g_flash = nullptr;
  }
}

// scrolls the page to the setting with that label, gives it the focus and
// makes its label blink a few times
static void point_at(const std::string &asked, const std::string &label, bool focus = true) {
  const fld::PageInfo *info = fld::resolve_page(asked);
  if (!info) return;
  auto it = g_created.find(info->id);
  if (it == g_created.end()) return;
  Fl_Widget *w = find_label(it->second, settings_search::normalize(label));
  if (!w) return;
  select_tabs_of(w);
  if (g_flash) {
    Fl::remove_timeout(flash_tick);
    g_flash->labelcolor(g_flash_label);
    g_flash->redraw_label();
  }
  int top = w->y() - g_content->y() + g_content->yposition() - 40;
  if (top > 0 && w->y() + w->h() > g_content->y() + g_content->h()) {
    g_content->scroll_to(g_content->xposition(), std::min(top, (int)g_content->scrollbar.maximum()));
  }
  if (focus && w->visible_focus() && w->active_r()) w->take_focus();
  g_flash = w;
  g_flash_label = w->labelcolor();
  g_flash_count = 0;
  Fl::add_timeout(0.05, flash_tick);
}

static void list_cb(Fl_Widget *, void *) {
  update_icons();
  int line = g_list->value();
  if (line < 1 || line > (int)g_entries.size()) return;
  const Entry &e = g_entries[line - 1];
  if (e.header) {
    // keep the current page selected
    rebuild_list();
    return;
  }
  if (!e.page_id.empty()) {
    show_page(e.page_id);
    if (!e.focus.empty()) point_at(e.page_id, e.focus);
  } else {
    for (auto &d : g_external)
      if (d.id == e.desktop_id) {
        d.launch();
        fld::status(fld::format(_("Starting %s…"), {d.name}));
      }
    rebuild_list();
  }
}

int main(int argc, char **argv) {
  fld::i18n_init(); // the page titles are read before init_app()
  if (argc > 1) {
    int rc = settings_cli::run(argc - 1, argv + 1, fld::fld_config_dir());
    if (rc >= 0) return rc;
  }
  std::string start;
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "-h" || a == "--help") {
      printf("Usage: fl-settings [PAGE]\n"
             "       fl-settings --list\n"
             "       fl-settings --get FILE.SECTION.KEY       (e.g. wm.behaviour.workspaces)\n"
             "       fl-settings --set FILE.SECTION.KEY=VALUE\n"
             "       fl-settings --unset FILE.SECTION.KEY\n"
             "       fl-settings --export ARCHIVE.tar.gz      (all of ~/.config/fldesktop)\n"
             "       fl-settings --import ARCHIVE.tar.gz\n");
      return 0;
    }
    if (a == "--list") {
      for (auto &p : fld::all_pages()) {
        const fld::PageInfo *shown = fld::resolve_page(p.id);
        if (shown && shown->id != p.id)
          printf("%-12s %s (a tab of %s)\n", p.id.c_str(), p.title.c_str(), shown->title.c_str());
        else
          printf("%-12s %s\n", p.id.c_str(), p.title.c_str());
      }
      for (auto &s : fld::skipped_pages())
        printf("%-12s (not in this build: needs %s)\n", s.first.c_str(), s.second.c_str());
      return 0;
    }
    if (a[0] != '-') start = a;
  }
  fld::init_app("fl-settings", argc, argv);
  Fl::lock(); // pages with background work (sound, network) report via Fl::awake

  // other settings programs ("More"): reading every desktop entry takes a
  // moment, so it is done in the background and the list grows when it is
  // done; the window shows at once
  std::thread([] {
    // not the apps of pages we have (fl-<page>.desktop, or named here)
    std::set<std::string> ours{"fl-settings.desktop"};
    for (auto &p : fld::all_pages()) {
      ours.insert("fl-" + p.id + ".desktop");
      if (p.id == "updates") ours.insert("fl-packages.desktop");
      if (p.id == "sound") ours.insert("fl-mixer.desktop");
    }
    auto *found = new std::vector<fld::DesktopEntry>;
    for (auto &d : fld::all_applications()) {
      bool settings = std::find(d.categories.begin(), d.categories.end(), "Settings") != d.categories.end();
      if (!settings || ours.count(d.id)) continue;
      found->push_back(d);
    }
    Fl::awake([](void *p) {
      auto *v = (std::vector<fld::DesktopEntry> *)p;
      g_external = std::move(*v);
      delete v;
      if (!g_external.empty() && g_list) rebuild_list();
    }, found);
  }).detach();

  // fits small screens; the page area scrolls when it is shorter than a page
  int sx, sy, sw, sh;
  Fl::screen_work_area(sx, sy, sw, sh);
  const int W = sw > 0 ? std::max(600, std::min(1020, sw - 40)) : 1020;
  // wide enough for the longest page title (translations run longer), within reason
  int SIDE = sw > 0 && sw < 960 ? 190 : 230;
  {
    fl_font(FL_HELVETICA, fld::ui_size(13));
    int widest = 0;
    for (auto &pg : fld::all_pages())
      if (fld::page_in_sidebar(pg)) widest = std::max(widest, (int)fl_width(("  " + pg.title).c_str()));
    SIDE = std::max(SIDE, std::min(widest + 16 + 14 + Fl::scrollbar_size(), std::min(SIDE + 90, W / 3)));
  }
  // at most 85% of the screen height: room above and below on 768 px screens
  // (780 on a 1080p screen: the Appearance page fits, Wallpaper included)
  const int H = sh > 0 ? std::max(320, std::min(780, sh * 85 / 100)) : 680;
  const fld::Palette &p = fld::palette();
  g_win = new Fl_Double_Window(W, H, _("Settings"));
  Fl_Group *side = new Fl_Group(0, 0, SIDE, H);
  side->box(FL_FLAT_BOX);
  side->color(p.bg);
  g_search = new fld::SearchInput(10, 10, SIDE - 20, 30, _("Search settings"));
  g_search->tooltip(_("Search settings"));
  g_search->when(FL_WHEN_CHANGED);
  g_search->callback([](Fl_Widget *, void *) {
    rebuild_list();
    // while searching, show the best match: a page whose title has a word
    // starting with the text, else the best single setting, else any page
    std::string q = fld::lower(fld::trim(g_search->value()));
    if (q.empty()) return;
    auto title_match = [&](const Entry &e) {
      std::string t = " " + fld::lower(e.label);
      return e.focus.empty() && t.find(" " + q) != std::string::npos;
    };
    const Entry *best = nullptr;
    for (auto &e : g_entries)
      if (!e.page_id.empty() && title_match(e)) { best = &e; break; }
    if (!best)
      for (auto &e : g_entries)
        if (!e.focus.empty()) { best = &e; break; }
    if (!best)
      for (auto &e : g_entries)
        if (!e.page_id.empty()) { best = &e; break; }
    if (!best) return;
    show_page(best->page_id);
    if (!best->focus.empty()) point_at(best->page_id, best->focus, false); // the typing goes on
  });
  g_list = new Fl_Hold_Browser(0, 50, SIDE, H - 50);
  g_list->box(FL_FLAT_BOX);
  g_list->color(p.bg);
  // 13 px text (at the default 14 px font) and 16 px icons: all the pages fit
  // on a 768 px screen; a larger font scrolls
  g_list->textsize(fld::ui_size(13));
  g_list->selection_color(p.accent);
  g_list->callback(list_cb);
  side->resizable(g_list);
  side->end();
  const int SB = 24; // the status bar
  g_content = new ContentArea(SIDE, 0, W - SIDE, H - SB);
  g_content->box(FL_FLAT_BOX);
  g_content->color(p.bg2);
  g_content->end();
  Fl_Box *bar = new Fl_Box(SIDE, H - SB, W - SIDE, SB);
  bar->box(FL_FLAT_BOX);
  bar->color(p.bg2);
  bar->labelsize(fld::ui_size(12));
  bar->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP);
  fld::set_status_bar(bar);
  g_win->resizable(g_content);
  g_win->end();
  g_win->size_range(600, 320);
  fld::set_window_icon(g_win, "fl-settings");

  rebuild_list();
  if (start.empty() || [&] { for (auto &pg : fld::all_pages()) if (pg.id == start) return false; return true; }())
    start = fld::all_pages().empty() ? "" : fld::all_pages()[0].id;
  if (!start.empty()) show_page(start);
  fld::remember_window_size(g_win, "fl-settings");
  g_win->show(); // not show(argc, argv): it resets the theme colors
  return Fl::run();
}
