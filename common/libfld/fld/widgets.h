// Small shared widgets
#pragma once
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Return_Button.H>
#include <FL/Fl_Round_Button.H>
#include <FL/Fl_Slider.H>
#include <FL/Fl_Tabs.H>
#include <functional>
#include <string>

namespace fld {

// Flat button with an optional theme icon, highlighted on hover.
class FlatButton : public Fl_Button {
public:
  FlatButton(int x, int y, int w, int h, const char *label = nullptr);
  void icon_name(const char *name, int size = 20);
  // sets the icon image (not owned; e.g. from fld::icon or fld::symbolic_icon)
  void icon_image(Fl_Image *img) { icon_ = img; redraw(); }
  void hover_color(Fl_Color c) { hover_col_ = c; }
  // label colour and icon drawn while hovered (e.g. accent_fg on an accent
  // hover_color, like the Apps menu's selected row); icon is not owned
  void hover_ink(Fl_Color label, Fl_Image *icon = nullptr) {
    hover_ink_ = label;
    hover_icon_ = icon;
    has_hover_ink_ = true;
  }
  void text_color(Fl_Color c) { labelcolor(c); }
  void active_look(bool on) { active_look_ = on; redraw(); }
  bool active_look() const { return active_look_; }
  int handle(int e) override;
protected:
  void draw() override;
private:
  bool hover_ = false, active_look_ = false;
  Fl_Color hover_c() const;
  Fl_Color hover_col_ = 0;
  Fl_Image *icon_ = nullptr;
  bool has_hover_ink_ = false;
  Fl_Color hover_ink_ = 0;
  Fl_Image *hover_icon_ = nullptr;
};

// Horizontal toolbar: add FlatButtons with add_button(); separators with add_separator().
class Toolbar : public Fl_Group {
public:
  Toolbar(int x, int y, int w, int h);
  FlatButton *add_button(const char *icon, const char *tooltip, Fl_Callback *cb, void *data,
                         const char *label = nullptr);
  void add_separator();
  // Adds an arbitrary widget of width w at the current position.
  void add_widget(Fl_Widget *w);
  int next_x() const { return next_x_; }
  int handle(int event) override; // empty parts move the window
protected:
  void draw() override;
private:
  int next_x_;
};

// The flat look of Files and Settings for the stock FLTK widgets, in every
// program: tabs underlined in the accent, check boxes and radio buttons
// filled with it, and keyboard focus as a 2 px accent ring (instead of
// FLTK's dotted box).
class Tabs : public Fl_Tabs {
public:
  Tabs(int x, int y, int w, int h, const char *label = nullptr);
  int handle(int event) override; // the strip right of the last tab moves the window
protected:
  void draw() override;
  void draw_tab(int x1, int x2, int W, int H, Fl_Widget *o, int flags, int what) override;
  int tab_positions() override; // measured in bold, as the shown tab's label is drawn
};

class CheckButton : public Fl_Check_Button {
public:
  CheckButton(int x, int y, int w, int h, const char *label = nullptr) : Fl_Check_Button(x, y, w, h, label) {}
protected:
  void draw() override;
};

class RadioButton : public Fl_Round_Button {
public:
  RadioButton(int x, int y, int w, int h, const char *label = nullptr) : Fl_Round_Button(x, y, w, h, label) {}
protected:
  void draw() override;
};

// The default button of a dialog (Enter presses it): filled with the accent
// instead of FLTK's small engraved return arrow, which was hard to see in the
// flat styles and in the dark theme.
class ReturnButton : public Fl_Return_Button {
public:
  ReturnButton(int x, int y, int w, int h, const char *label = nullptr) : Fl_Return_Button(x, y, w, h, label) {}
protected:
  void draw() override;
};

// A horizontal slider in the desktop's flat style: a rounded track filled
// with the accent up to the value, and a round knob while the pointer is
// over it, it is dragged or has the focus. Clicking anywhere on the track
// jumps there; the mouse wheel steps by wheel_step(). color() is the
// background behind it, selection_color() the fill.
class Slider : public Fl_Slider {
public:
  Slider(int x, int y, int w, int h, const char *label = nullptr);
  void track_color(Fl_Color c) { track_ = c; redraw(); }
  Fl_Color track_color() const { return track_; }
  void knob_color(Fl_Color c) { knob_ = c; redraw(); }
  // 0 (the default): a twentieth of the range
  void wheel_step(double s) { wheel_step_ = s; }
  // Text shown in a tooltip for the value under the pointer (the time to
  // seek to), or none when empty
  std::function<std::string(double)> hover_text;
  // The value under x (a window coordinate)
  double value_at(int x) const;
  int handle(int e) override;
protected:
  void draw() override;
private:
  Fl_Color track_ = 0, knob_ = FL_WHITE;
  double wheel_step_ = 0;
  bool hover_ = false;
  std::string tip_;
  int knob_r() const;
};

// A text field for searching or filtering: a magnifier and, while it is
// empty, a dim placeholder ("Search applications").
class SearchInput : public Fl_Input {
public:
  SearchInput(int x, int y, int w, int h, const char *placeholder = nullptr);
  void placeholder(const char *text) { placeholder_ = text ? text : ""; redraw(); }
protected:
  void draw() override;
private:
  std::string placeholder_;
};

// Draws the keyboard focus ring: 2 px of the accent around x, y, w, h.
void draw_focus_ring(int x, int y, int w, int h, int radius = 4);

// Escapes '@' so FLTK does not treat it as a symbol prefix in labels/fl_draw boxes.
std::string escape_at(const std::string &s);

void about_dialog(const char *app_name, const char *icon, const char *description);

// Asks for one line of text in a small dialog titled `title`: `prompt` above
// the field, `text` in it, the first `select` bytes selected (-1: all) so that
// typing replaces them. `ok_label` names the button ("Create", "Rename").
// Returns false when cancelled; `text` then keeps its value.
bool ask_text(const char *title, const char *prompt, std::string &text, int select = -1,
              const char *ok_label = "OK");

} // namespace fld
