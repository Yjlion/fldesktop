#include "fld/login_screen.h"

#include <FL/Fl_Secret_Input.H>
#include <FL/Fl_Window.H>
#include <FL/fl_draw.H>

#include "fld/theme.h"

namespace fld {
namespace login {

const Fl_Color kCardColor = fl_rgb_color(0x10, 0x16, 0x22);
const Fl_Color kScreenColor = fl_rgb_color(0x1b, 0x2a, 0x44);

static const Fl_Boxtype kFieldBox = (Fl_Boxtype)(FL_FREE_BOXTYPE + 0);
static const Fl_Color kScreenButton = fl_rgb_color(0x16, 0x20, 0x31);
static const Fl_Color kScreenButtonHover = fl_rgb_color(0x24, 0x33, 0x4c);
static const Fl_Color kScreenButtonBorder = fl_rgb_color(0x3a, 0x4a, 0x63);

static void field_box_draw(int x, int y, int w, int h, Fl_Color c) {
  fl_color(kCardColor); // the corners
  fl_rectf(x, y, w, h);
  fl_color(c);
  fl_rounded_rectf(x, y, w, h, 6);
  fl_color(fl_color_average(c, FL_BLACK, 0.75f));
  fl_rounded_rect(x, y, w, h, 6);
}

void init_style() {
  static bool done = false;
  if (done) return;
  done = true;
  Fl::set_boxtype(kFieldBox, field_box_draw, 10, 2, 20, 4);
}

Fl_Boxtype field_box() {
  init_style();
  return kFieldBox;
}

void draw_card(int x, int y, int w, int h) {
  fl_color(kCardColor);
  fl_rounded_rectf(x, y, w, h, 14);
}

void draw_focus_ring(Fl_Widget *w) {
  if (Fl::focus() != w) return;
  fl_color(palette().accent);
  fl_line_style(FL_SOLID, 2);
  fl_rounded_rect(w->x(), w->y(), w->w(), w->h(), 6);
  fl_line_style(0);
}

void style_label(Fl_Widget *w) {
  w->labelcolor(FL_WHITE);
  w->labelsize(13);
  w->align(FL_ALIGN_TOP_LEFT);
}

void style_accent_button(Fl_Button *b) {
  b->box(field_box());
  b->down_box(field_box());
  b->color(palette().accent);
  b->selection_color(fl_darker(palette().accent));
  b->labelcolor(FL_WHITE);
}

template <class Input> void Field<Input>::setup(Fl_Input *in) {
  in->cursor_color(palette().accent);
  in->selection_color(palette().accent);
}

// FLTK redraws only the changed part of a field's text, and erases it with
// the box drawn over just that part: the box's card-coloured corners then
// showed as a dark block in the middle of the field. A field is small:
// always draw all of it.
template <class Input> void Field<Input>::draw() {
  this->clear_damage(FL_DAMAGE_ALL);
  Input::draw();
  draw_focus_ring(this);
}

template class Field<Fl_Input>;
template class Field<Fl_Secret_Input>;

FieldChoice::FieldChoice(int x, int y, int w, int h, const char *l) : Fl_Choice(x, y, w, h, l) {
  box(field_box());
  down_box(FL_FLAT_BOX);
  color(FL_BACKGROUND2_COLOR);
  textsize(15);
}

void FieldChoice::draw() {
  draw_box(field_box(), color());
  int ax = x() + w() - 22, ay = y() + h() / 2;
  fl_color(active_r() ? textcolor() : fl_inactive(textcolor()));
  fl_line_style(FL_SOLID | FL_CAP_ROUND | FL_JOIN_ROUND, 2);
  fl_line(ax - 5, ay - 2, ax, ay + 3, ax + 5, ay - 2);
  fl_line_style(0);
  if (const Fl_Menu_Item *m = mvalue()) {
    fl_font(textfont(), textsize());
    fl_color(active_r() ? textcolor() : fl_inactive(textcolor()));
    fl_draw(m->label(), x() + 10, y(), w() - 44, h(), FL_ALIGN_LEFT | FL_ALIGN_CLIP);
  }
  draw_focus_ring(this);
  draw_label();
}

int FieldChoice::handle(int e) {
  if (e == FL_FOCUS || e == FL_UNFOCUS) redraw();
  return Fl_Choice::handle(e);
}

ScreenButton::ScreenButton(int x, int y, int w, int h, const char *l) : Fl_Button(x, y, w, h, l) {
  box(FL_NO_BOX);
  labelcolor(fl_rgb_color(0xdd, 0xe3, 0xea));
  labelsize(14);
}

void ScreenButton::draw() {
  bool down = value() != 0;
  bool hover = Fl::belowmouse() == this && active_r();
  fl_color(down ? kCardColor : hover ? kScreenButtonHover : kScreenButton);
  fl_rounded_rectf(x(), y(), w(), h(), 8);
  fl_color(hover || down ? palette().accent : kScreenButtonBorder);
  fl_rounded_rect(x(), y(), w(), h(), 8);
  draw_label();
  if (Fl::focus() == this && visible_focus()) draw_focus_ring(this);
}

int ScreenButton::handle(int e) {
  int r = Fl_Button::handle(e);
  switch (e) {
    case FL_ENTER: case FL_LEAVE: case FL_PUSH: case FL_RELEASE: case FL_DRAG:
    case FL_FOCUS: case FL_UNFOCUS:
      // the rounded corners show what is under the button: redraw that too
      if (Fl_Window *win = window()) win->damage(FL_DAMAGE_ALL, x(), y(), w(), h());
      if (e == FL_ENTER || e == FL_LEAVE) r = 1;
      break;
  }
  return r;
}

} // namespace login
} // namespace fld
