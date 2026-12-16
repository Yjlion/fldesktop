// fl-term: split panes and the search bar
#include "fld/i18n.h"
#include "term_app.h"


// ---- split panes ----------------------------------------------------------------

// Ctrl+Shift+E (side by side) and Ctrl+Shift+O (above and below): a shell in
// the focused pane's folder, sharing its place
void split_pane(bool side_by_side) {
  if (g.tabs.empty()) return;
  Tab &tb = g.tabs[(size_t)g.current];
  TermWidget *from = tb.term;
  TabSpec s;
  s.cwd = from->current_dir();
  s.profile = tb.spec.profile;
  if (!s.profile.empty()) apply_profile(s, s.profile);
  g.area->begin();
  TermWidget *t = new TermWidget(g.area->x(), g.area->y(), 100, 100);
  g.area->end();
  setup_term(t, s);
  if (tb.own_scheme && !tb.spec.scheme.empty()) t->set_colors(*scheme_colors(tb.spec.scheme));
  tb.tree.split((intptr_t)from, (intptr_t)t, side_by_side);
  tb.panes.push_back(t);
  // the tab's shared input: what is typed in one pane goes to the others
  t->on_typed = [](TermWidget *from, const char *s, size_t n) {
    for (auto &tab : g.tabs) {
      if (std::find(tab.panes.begin(), tab.panes.end(), from) == tab.panes.end()) continue;
      if (!tab.broadcast) return;
      for (TermWidget *p : tab.panes)
        if (p != from) p->send_input(s, n);
      return;
    }
  };
  tb.term = t;
  layout_tab(tb);
  if (!t->start(s.cmd, s.cwd)) {
    close_pane(t);
    return;
  }
  t->show();
  t->take_focus();
  g.area->redraw();
}

void close_pane(TermWidget *t) {
  int i = index_of(t);
  if (i < 0) return;
  Tab &tb = g.tabs[(size_t)i];
  if (tb.panes.size() <= 1) {
    close_tab(i);
    return;
  }
  // the focus goes to the pane that takes the place, or the first one
  tb.tree.remove((intptr_t)t);
  tb.panes.erase(std::remove(tb.panes.begin(), tb.panes.end(), t), tb.panes.end());
  if (tb.term == t) tb.term = (TermWidget *)tb.tree.ids().front();
  g.area->remove(t);
  Fl::delete_widget(t);
  layout_tab(tb);
  g.area->redraw();
  if (i == g.current) {
    tb.term->take_focus();
    update_title();
  }
}

void focus_pane(term::Dir d) {
  if (g.tabs.empty()) return;
  Tab &tb = g.tabs[(size_t)g.current];
  auto id = tb.tree.neighbor((intptr_t)tb.term, d, area_rect(), PANE_GAP);
  if (id) ((TermWidget *)id)->take_focus();
}

// The terminals' group: paints the gaps between panes and drags them
class PaneArea : public Fl_Group {
public:
  PaneArea(int x, int y, int w, int h) : Fl_Group(x, y, w, h) {}
  void draw() override {
    Fl_Group::draw();
    if (g.tabs.empty()) return;
    Tab &tb = g.tabs[(size_t)g.current];
    if (tb.panes.size() < 2) return;
    for (auto &r : tb.tree.dividers(area_rect(), PANE_GAP)) fl_rectf(r.x, r.y, r.w, r.h, fld::palette().bg);
    // the focused pane gets a line along its top
    fl_color(fld::palette().accent);
    fl_rectf(tb.term->x(), tb.term->y(), tb.term->w(), 2);
  }
  int handle(int e) override {
    if (!g.tabs.empty()) {
      Tab &tb = g.tabs[(size_t)g.current];
      bool vbar = false;
      switch (e) {
        case FL_PUSH:
          if (tb.tree.drag_begin(area_rect(), PANE_GAP, Fl::event_x(), Fl::event_y())) return 1;
          break;
        case FL_DRAG:
          if (tb.tree.dragging()) {
            tb.tree.drag_to(Fl::event_x(), Fl::event_y());
            layout_tab(tb);
            redraw();
            return 1;
          }
          break;
        case FL_RELEASE:
          if (tb.tree.dragging()) {
            tb.tree.drag_end();
            return 1;
          }
          break;
        case FL_MOVE:
        case FL_ENTER:
          if (tb.panes.size() > 1 && tb.tree.divider_at(area_rect(), PANE_GAP, Fl::event_x(), Fl::event_y(), &vbar)) {
            window()->cursor(vbar ? FL_CURSOR_WE : FL_CURSOR_NS);
            return 1;
          }
          window()->cursor(FL_CURSOR_DEFAULT);
          break;
      }
    }
    return Fl_Group::handle(e);
  }
};

Fl_Group *make_pane_area(int X, int Y, int W, int H) { return new PaneArea(X, Y, W, H); }

// ---- search in the scrollback ----------------------------------------------------

void search_bar(bool on) {
  if (on == (bool)g.search->visible()) {
    if (on) {
      g.search_in->take_focus();
      g.search_in->insert_position(0, g.search_in->size());
    }
    return;
  }
  if (on) g.search->show();
  else {
    g.search->hide();
    if (TermWidget *t = cur()) {
      t->clear_selection();
      t->scroll_to(0);
      t->take_focus();
    }
  }
  relayout();
  if (on) g.search_in->take_focus();
}

// older: towards the start of the scrollback
static void search_step(bool older) {
  TermWidget *t = cur();
  if (!t || !*g.search_in->value()) return;
  std::u32string needle = term::to_u32(g.search_in->value());
  auto lines = t->all_lines();
  long line;
  int col;
  if (!t->selection_start(line, col)) {
    // from the end of the text for older, from the start for newer
    line = older ? (long)lines.size() - 1 : 0;
    col = older ? (int)(lines.empty() ? 0 : lines.back().size() + 1) : -1;
  }
  term::Match m = term::find_in_lines(lines, needle, line, col, older, !g.search_case->value());
  if (m.line < 0) {
    g.search_msg->label(_("No matches"));
    t->clear_selection();
    return;
  }
  g.search_msg->label("");
  t->show_match(m.line, m.col, m.len);
}

void make_search_bar(int W, int H) {
  g.search = new Fl_Group(0, H - 34, W, 34);
  g.search->box(FL_FLAT_BOX);
  g.search->color(fld::palette().bg);
  g.search_in = new Fl_Input(8, H - 30, 200, 26);                         // 0
  g.search_in->when(FL_WHEN_ENTER_KEY_ALWAYS);
  g.search_in->callback([](Fl_Widget *, void *) { search_step(!(Fl::event_state() & FL_SHIFT)); });
  g.search_in->tooltip(_("Enter: older, Shift+Enter: newer, Escape: close"));
  auto *prev = new Fl_Button(0, H - 30, 34, 26, "@8->");                  // 1
  prev->tooltip(_("Older (Enter)"));
  prev->callback([](Fl_Widget *, void *) { search_step(true); });
  g.search_case = new fld::CheckButton(0, H - 30, 110, 26, _("Match case"));  // 2
  g.search_msg = new Fl_Box(0, H - 30, 120, 26);                           // 3
  g.search_msg->align(FL_ALIGN_INSIDE | FL_ALIGN_RIGHT);
  g.search_msg->labelcolor(fld::palette().fg_dim);
  auto *close = new Fl_Button(0, H - 30, 28, 26, "@1+");                  // 4
  close->label("\u00d7");
  close->tooltip(_("Close (Escape)"));
  close->callback([](Fl_Widget *, void *) { search_bar(false); });
  auto *next = new Fl_Button(0, H - 30, 34, 26, "@2->");                  // 5
  next->tooltip(_("Newer (Shift+Enter)"));
  next->callback([](Fl_Widget *, void *) { search_step(false); });
  g.search->end();
  g.search->hide();
}
