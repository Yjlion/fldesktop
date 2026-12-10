// The look of the login screen (fl-greet) and the lock screen (fl-lock): a
// dark card on the wallpaper with rounded fields, an accent button, and
// rounded buttons straight on the wallpaper (Keyboard, Restart, Shut Down).
#pragma once
#include <FL/Fl.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Input.H>

namespace fld {
namespace login {

// the card behind the fields, and the background the boot splash also uses
extern const Fl_Color kCardColor;   // #101622
extern const Fl_Color kScreenColor; // #1b2a44

// Registers the box types below. Call once, after init_app().
void init_style();
// A rounded, flat field; its corners are filled with the card colour, so it
// belongs on the card.
Fl_Boxtype field_box();
// The card itself, rounded.
void draw_card(int x, int y, int w, int h);
// The accent ring around a field that has the keyboard focus.
void draw_focus_ring(Fl_Widget *w);
// A field's label above it, in white.
void style_label(Fl_Widget *w);
// The card's main button (Log In, Unlock): filled with the accent.
void style_accent_button(Fl_Button *b);

// A text field on the card (user name, password); made for Fl_Input and
// Fl_Secret_Input
template <class Input> class Field : public Input {
public:
  Field(int x, int y, int w, int h, const char *l = nullptr) : Input(x, y, w, h, l) {
    this->box(field_box());
    this->color(FL_BACKGROUND2_COLOR);
    this->textsize(15);
    setup(this);
  }
  void draw() override;
  int handle(int e) override {
    if (e == FL_FOCUS || e == FL_UNFOCUS) this->redraw();
    return Input::handle(e);
  }
private:
  static void setup(Fl_Input *in); // cursor and selection in the accent
};

// A drop-down list on the card (user, session): the field with a chevron
class FieldChoice : public Fl_Choice {
public:
  FieldChoice(int x, int y, int w, int h, const char *l = nullptr);
  void draw() override;
  int handle(int e) override;
};

// A button straight on the wallpaper: rounded and dark, with a light label.
// Its corners show the wallpaper, so a change of its look redraws what is
// under it too.
class ScreenButton : public Fl_Button {
public:
  ScreenButton(int x, int y, int w, int h, const char *l = nullptr);
  void draw() override;
  int handle(int e) override;
};

} // namespace login
} // namespace fld
