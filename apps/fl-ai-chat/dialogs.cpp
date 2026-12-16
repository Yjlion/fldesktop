#include "dialogs.h"

#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Float_Input.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Hold_Browser.H>
#include <FL/Fl_Image.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Int_Input.H>
#include <FL/Fl_Menu_Button.H>
#include <FL/Fl_PNG_Image.H>
#include <FL/Fl_Secret_Input.H>
#include <FL/Fl_Text_Buffer.H>
#include <FL/Fl_Text_Editor.H>
#include <FL/fl_ask.H>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <unistd.h>

#include "codec.h"
#include "fld/file_dialog.h"
#include "fld/i18n.h"
#include "fld/icons.h"
#include "fld/menus.h"
#include "fld/theme.h"
#include "fld/util.h"
#include "fld/widgets.h"
#include "keys.h"

namespace aichat {

namespace {

// a modal window: runs until it is hidden
void run_modal(Fl_Double_Window *w) {
  w->set_modal();
  w->show();
  while (w->shown()) Fl::wait();
}

// a multi-line editor with its label above it
struct TextArea {
  Fl_Text_Buffer *buf;
  Fl_Text_Editor *ed;
  TextArea(int x, int y, int w, int h, const char *label) {
    buf = new Fl_Text_Buffer();
    ed = new Fl_Text_Editor(x, y, w, h, label);
    ed->buffer(buf);
    ed->align(FL_ALIGN_TOP_LEFT);
    ed->wrap_mode(Fl_Text_Display::WRAP_AT_BOUNDS, 0);
    ed->textsize(FL_NORMAL_SIZE);
  }
  std::string get() const {
    char *t = buf->text();
    std::string s = t ? t : "";
    free(t);
    return s;
  }
  void set(const std::string &s) { buf->text(s.c_str()); }
};

std::string num_text(double v, bool integer) {
  if (v < 0) return "";
  char b[32];
  snprintf(b, sizeof b, integer ? "%.0f" : "%g", v);
  return b;
}

double num_value(Fl_Input *in, double def) {
  std::string s = fld::trim(in->value());
  return s.empty() ? def : atof(s.c_str());
}

} // namespace

bool edit_text_dialog(const std::string &title, std::string &text) {
  bool ok = false;
  Fl_Double_Window w(560, 380, title.c_str());
  TextArea t(10, 10, 540, 320, nullptr);
  t.set(text);
  Fl_Button cancel(330, 340, 105, 30, _("Cancel"));
  fld::ReturnButton save(445, 340, 105, 30, _("Save"));
  cancel.callback([](Fl_Widget *b, void *) { b->window()->hide(); });
  save.callback(
      [](Fl_Widget *b, void *d) {
        *(bool *)d = true;
        b->window()->hide();
      },
      &ok);
  w.end();
  w.resizable(t.ed);
  run_modal(&w);
  if (ok) text = t.get();
  delete t.ed;
  delete t.buf;
  return ok;
}

// ---- the services ------------------------------------------------------------

namespace {

struct Services {
  Settings *s;
  std::map<std::string, std::string> keys;     // edited, by original name
  std::map<std::string, std::string> original; // current name → name it had
  std::set<std::string> touched;               // keys that were edited
  int sel = -1;
  bool loading = false;
  Fl_Double_Window *win;
  Fl_Hold_Browser *list;
  Fl_Input *name, *url, *model, *image_model, *speech_model, *voice, *transcribe_model, *wf_image, *wf_audio;
  Fl_Secret_Input *key;
  Fl_Box *kind, *about, *key_note, *test_out;
  Fl_Choice *tmpl, *audio_in;
  fld::CheckButton *c_vision, *c_pdf, *c_image, *c_speech, *c_audio_in;
  Fl_Button *remove, *test, *wf_image_b, *wf_audio_b;
  Fl_Group *form;

  BackendConfig *cur() { return sel >= 0 && sel < (int)s->backends.size() ? &s->backends[sel] : nullptr; }

  void fill_list() {
    list->clear();
    for (auto &b : s->backends) list->add(b.name.c_str());
    if (sel >= 0) list->select(sel + 1);
  }

  void show() {
    BackendConfig *c = cur();
    loading = true;
    if (!c) {
      form->deactivate();
      remove->deactivate();
      loading = false;
      return;
    }
    form->activate();
    remove->activate();
    const Preset *p = find_preset(c->preset);
    kind->copy_label(p ? _(p->label) : type_id(c->type));
    about->copy_label(p ? _(p->about) : "");
    name->value(c->name.c_str());
    url->value(c->url.c_str());
    model->value(c->model.c_str());
    std::string orig = original.count(c->name) ? original[c->name] : c->name;
    if (!keys.count(orig)) keys[orig] = load_key(*c);
    key->value(keys[orig].c_str());
    image_model->value(c->image_model.c_str());
    speech_model->value(c->speech_model.c_str());
    voice->value(c->voice.c_str());
    transcribe_model->value(c->transcribe_model.c_str());
    wf_image->value(c->comfy_image.c_str());
    wf_audio->value(c->comfy_audio.c_str());
    int ti = 0;
    for (size_t i = 0; i < templates().size(); i++)
      if (templates()[i].id == c->template_id) ti = (int)i;
    tmpl->value(ti);
    c_vision->value(c->caps & CapVision ? 1 : 0);
    c_pdf->value(c->caps & CapPdf ? 1 : 0);
    c_image->value(c->caps & CapImage ? 1 : 0);
    c_speech->value(c->caps & CapSpeech ? 1 : 0);
    c_audio_in->value(c->caps & CapAudioIn && !c->audio_in.empty() ? 1 : 0);
    audio_in->value(c->audio_in == "inline" ? 1 : 0);
    bool oa = c->type == Type::OpenAI, raw = c->type == Type::Kobold || c->type == Type::Horde,
         comfy = c->type == Type::Comfy;
    for (Fl_Widget *w :
         std::initializer_list<Fl_Widget *>{image_model, speech_model, transcribe_model, c_pdf, c_image, c_speech})
      oa ? w->activate() : w->deactivate();
    (oa || c->type == Type::Kobold) ? voice->activate() : voice->deactivate();
    (oa || c->type == Type::Kobold) ? c_audio_in->activate() : c_audio_in->deactivate();
    (oa || c->type == Type::Kobold) && c_audio_in->value() ? audio_in->activate() : audio_in->deactivate();
    (oa || c->type == Type::Kobold) ? c_vision->activate() : c_vision->deactivate();
    raw ? tmpl->activate() : tmpl->deactivate();
    for (Fl_Widget *w : std::initializer_list<Fl_Widget *>{wf_image, wf_audio, wf_image_b, wf_audio_b})
      comfy ? w->activate() : w->deactivate();
    key_note->label(keyring_available() ? _("Kept in your keyring.")
                                        : _("No keyring: the key is kept until you close the app."));
    test_out->label("");
    loading = false;
    win->redraw();
  }

  void store() {
    BackendConfig *c = cur();
    if (!c || loading) return;
    std::string n = fld::trim(name->value());
    if (!n.empty() && n != c->name) {
      bool clash = false;
      for (auto &b : s->backends) clash = clash || (&b != c && b.name == n);
      if (!clash) {
        std::string orig = original.count(c->name) ? original[c->name] : c->name;
        original.erase(c->name);
        original[n] = orig;
        c->name = n;
        list->text(sel + 1, n.c_str());
      }
    }
    c->url = fld::trim(url->value());
    // a service of one's own may be on plain HTTP (on the local network)
    if (c->preset == "custom") c->local = fld::starts_with(c->url, "http://");
    c->model = fld::trim(model->value());
    std::string orig = original.count(c->name) ? original[c->name] : c->name;
    if (keys[orig] != key->value()) {
      keys[orig] = key->value();
      touched.insert(orig);
    }
    c->image_model = fld::trim(image_model->value());
    c->speech_model = fld::trim(speech_model->value());
    c->voice = fld::trim(voice->value());
    c->transcribe_model = fld::trim(transcribe_model->value());
    c->comfy_image = fld::trim(wf_image->value());
    c->comfy_audio = fld::trim(wf_audio->value());
    c->template_id = templates()[tmpl->value() < 0 ? 0 : tmpl->value()].id;
    auto flag = [&](fld::CheckButton *b, unsigned cap) { c->caps = b->value() ? (c->caps | cap) : (c->caps & ~cap); };
    if (c->type == Type::OpenAI) {
      flag(c_pdf, CapPdf);
      flag(c_image, CapImage);
      flag(c_speech, CapSpeech);
      c->caps = (c->caps & CapImage) ? (c->caps | CapImageEdit) : (c->caps & ~CapImageEdit);
    }
    if (c->type == Type::OpenAI || c->type == Type::Kobold) {
      flag(c_vision, CapVision);
      flag(c_audio_in, CapAudioIn);
      c->audio_in = c_audio_in->value() ? (audio_in->value() == 1 ? "inline" : "transcribe") : "";
      if (c->audio_in == "transcribe") c->caps |= CapTranscribe;
      c_audio_in->value() ? audio_in->activate() : audio_in->deactivate();
    }
  }

  void add(const Preset &p) {
    store();
    std::string n = _(p.label);
    for (int i = 2; find_backend(*s, n); i++) n = std::string(_(p.label)) + " " + std::to_string(i);
    BackendConfig c = config_from_preset(p, n);
    keys[n] = c.key;
    touched.insert(n);
    c.key.clear();
    s->backends.push_back(c);
    sel = (int)s->backends.size() - 1;
    fill_list();
    show();
    if (!p.local && *p.key_env) key->take_focus();
  }

  void del() {
    BackendConfig *c = cur();
    if (!c) return;
    if (fl_choice(_("Remove %s? Its key is removed from the keyring too."), _("Cancel"), _("Remove"), nullptr,
                  fld::Menu::text(c->name).c_str()) != 1)
      return;
    std::string orig = original.count(c->name) ? original[c->name] : c->name;
    forget_key(orig);
    keys.erase(orig);
    touched.erase(orig);
    s->backends.erase(s->backends.begin() + sel);
    sel = std::min(sel, (int)s->backends.size() - 1);
    fill_list();
    show();
  }

  void run_test() {
    store();
    BackendConfig *c = cur();
    if (!c) return;
    BackendConfig cfg = *c;
    std::string orig = original.count(c->name) ? original[c->name] : c->name;
    cfg.key = keys[orig];
    test_out->label(_("Asking…"));
    test->deactivate();
    Fl::flush();
    std::atomic<bool> done{false};
    bool ok = false;
    std::vector<std::string> models;
    std::string err;
    Mode m = can(cfg, Mode::Chat) ? Mode::Chat : Mode::Image;
    std::thread t([&] {
      Http http;
      ok = list_models(cfg, m, http, models, err);
      done = true;
      Fl::awake();
    });
    while (!done) Fl::wait(0.1);
    t.join();
    test->activate();
    if (!ok) {
      test_out->copy_label((std::string(_("It does not work: ")) + err).c_str());
      return;
    }
    std::string msg =
        fld::format(P_("It works: %d model.", "It works: %d models.", models.size()), {std::to_string(models.size())});
    if (cfg.model.empty() && !models.empty() && can(cfg, Mode::Chat)) {
      c->model = models.front();
      model->value(c->model.c_str());
    }
    test_out->copy_label(msg.c_str());
  }

  void pick_workflow(Fl_Input *in) {
    fld::FileDialogOptions o;
    o.title = _("A ComfyUI workflow (saved with Export (API))");
    o.filters = {{_("Workflows"), {"*.json"}, {}}};
    auto r = fld::run_file_dialog(o);
    if (r.ok && !r.paths.empty()) {
      in->value(r.paths[0].c_str());
      store();
    }
  }
};

} // namespace

void services_dialog(Settings &s, const std::string &select) {
  Services d;
  d.s = &s;
  for (size_t i = 0; i < s.backends.size(); i++)
    if (s.backends[i].name == select) d.sel = (int)i;
  if (d.sel < 0 && !s.backends.empty()) d.sel = 0;
  const int W = 760, H = 560, L = 210, FX = L + 150, FW = W - FX - 14;
  Fl_Double_Window win(W, H, _("Services"));
  d.win = &win;
  d.list = new Fl_Hold_Browser(10, 10, L - 20, H - 60);
  d.list->format_char(0);
  d.list->callback(
      [](Fl_Widget *w, void *p) {
        Services *d = (Services *)p;
        d->store();
        int v = ((Fl_Hold_Browser *)w)->value();
        if (v > 0) {
          d->sel = v - 1;
          d->show();
        }
      },
      &d);
  Fl_Menu_Button *add = new Fl_Menu_Button(10, H - 42, 100, 30, _("Add"));
  for (auto &p : presets())
    add->add(
        fld::Menu::text(_(p.label)).c_str(), 0,
        [](Fl_Widget *w, void *pp) {
          Services *d = (Services *)w->user_data();
          d->add(*(const Preset *)pp);
        },
        (void *)&p);
  add->user_data(&d);
  d.remove = new Fl_Button(116, H - 42, 84, 30, _("Remove"));
  d.remove->callback([](Fl_Widget *, void *p) { ((Services *)p)->del(); }, &d);

  d.form = new Fl_Group(L, 0, W - L, H - 50);
  int y = 12;
  auto row = [&](const char *label, int h = 28) {
    int r = y;
    y += h + 8;
    (void)label;
    return r;
  };
  d.kind = new Fl_Box(L, row(nullptr, 24), W - L - 14, 24);
  d.kind->labelfont(FL_HELVETICA_BOLD);
  d.kind->labelsize(FL_NORMAL_SIZE + 2);
  d.kind->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT);
  d.about = new Fl_Box(L, row(nullptr, 36), W - L - 14, 36);
  d.about->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT | FL_ALIGN_WRAP | FL_ALIGN_TOP);
  d.about->labelcolor(fld::palette().fg_dim);
  auto input = [&](const char *label, Fl_Input *in) {
    in->label(label);
    in->align(FL_ALIGN_LEFT);
    in->when(FL_WHEN_CHANGED);
    in->callback([](Fl_Widget *, void *p) { ((Services *)p)->store(); }, &d);
    return in;
  };
  d.name = input(_("Name:"), new Fl_Input(FX, row(""), FW, 28));
  d.url = input(_("Address:"), new Fl_Input(FX, row(""), FW, 28));
  d.key = (Fl_Secret_Input *)input(_("API key:"), new Fl_Secret_Input(FX, row(""), FW, 28));
  d.key_note = new Fl_Box(FX, y - 8, FW, 20);
  d.key_note->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT);
  d.key_note->labelsize(FL_NORMAL_SIZE - 2);
  d.key_note->labelcolor(fld::palette().fg_dim);
  y += 14;
  d.model = input(_("Model:"), new Fl_Input(FX, row(""), FW - 100, 28));
  d.test = new Fl_Button(FX + FW - 92, d.model->y(), 92, 28, _("Test"));
  d.test->callback([](Fl_Widget *, void *p) { ((Services *)p)->run_test(); }, &d);
  d.test_out = new Fl_Box(FX, y - 8, FW, 20);
  d.test_out->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT | FL_ALIGN_CLIP);
  d.test_out->labelsize(FL_NORMAL_SIZE - 2);
  y += 14;
  int hw = (FW - 120) / 2;
  d.image_model = input(_("Picture model:"), new Fl_Input(FX, row(""), hw, 28));
  d.speech_model = input(_("Speech:"), new Fl_Input(FX + FW - hw, d.image_model->y(), hw, 28));
  d.transcribe_model = input(_("Writing out:"), new Fl_Input(FX, row(""), hw, 28));
  d.voice = input(_("Voice:"), new Fl_Input(FX + FW - hw, d.transcribe_model->y(), hw, 28));
  d.tmpl = new Fl_Choice(FX, row(""), FW, 28, _("Prompt format:"));
  for (auto &t : templates()) d.tmpl->add(fld::Menu::text(_(t.label.c_str())).c_str());
  d.tmpl->callback([](Fl_Widget *, void *p) { ((Services *)p)->store(); }, &d);
  d.wf_image = input(_("Picture workflow:"), new Fl_Input(FX, row(""), FW - 92, 28));
  d.wf_image_b = new Fl_Button(FX + FW - 84, d.wf_image->y(), 84, 28, _("Choose…"));
  d.wf_image_b->callback([](Fl_Widget *, void *p) { ((Services *)p)->pick_workflow(((Services *)p)->wf_image); }, &d);
  d.wf_audio = input(_("Sound workflow:"), new Fl_Input(FX, row(""), FW - 92, 28));
  d.wf_audio_b = new Fl_Button(FX + FW - 84, d.wf_audio->y(), 84, 28, _("Choose…"));
  d.wf_audio_b->callback([](Fl_Widget *, void *p) { ((Services *)p)->pick_workflow(((Services *)p)->wf_audio); }, &d);
  auto check = [&](const char *label, int x, int yy, int w) {
    auto *b = new fld::CheckButton(x, yy, w, 24, label);
    b->callback([](Fl_Widget *, void *p) { ((Services *)p)->store(); }, &d);
    return b;
  };
  int cy = row("", 24), cw = (W - L - 14) / 3;
  d.c_vision = check(_("Looks at pictures"), L, cy, cw);
  d.c_pdf = check(_("Reads PDFs"), L + cw, cy, cw);
  d.c_image = check(_("Makes pictures"), L + 2 * cw, cy, cw);
  cy = row("", 24);
  d.c_speech = check(_("Reads aloud"), L, cy, cw);
  d.c_audio_in = check(_("Takes recordings:"), L + cw, cy, cw);
  d.audio_in = new Fl_Choice(L + 2 * cw, cy - 2, cw, 28);
  d.audio_in->add(fld::Menu::text(_("Written out first")).c_str());
  d.audio_in->add(fld::Menu::text(_("As sound")).c_str());
  d.audio_in->callback([](Fl_Widget *, void *p) { ((Services *)p)->store(); }, &d);
  d.form->end();

  fld::ReturnButton *close = new fld::ReturnButton(W - 114, H - 42, 100, 30, _("Close"));
  close->callback([](Fl_Widget *w, void *) { w->window()->hide(); });
  win.end();
  win.callback([](Fl_Widget *w, void *) { w->hide(); });
  d.fill_list();
  d.show();
  run_modal(&win);
  d.store();

  // the keys: into the keyring, under the services' final names
  std::string err;
  bool session_only = false;
  for (auto &b : s.backends) {
    std::string orig = d.original.count(b.name) ? d.original[b.name] : b.name;
    if (orig != b.name && !d.touched.count(orig)) rename_key(orig, b.name);
    if (!d.touched.count(orig)) continue;
    const Preset *p = find_preset(b.preset);
    std::string k = d.keys[orig];
    // the anonymous Horde key needs no saving
    if (p && k == p->default_key) k.clear();
    if (orig != b.name) forget_key(orig);
    if (!store_key(b.name, k, err)) session_only = true;
  }
  save_settings(s, settings_path());
  if (session_only)
    fl_message("%s", _("There is no keyring to keep API keys in, so they are kept only until AI Chat is closed."));
}

// ---- a chat's settings ----------------------------------------------------------

bool chat_settings_dialog(Chat &c, const BackendConfig *b, Settings &s) {
  bool ok = false;
  const int W = 600, H = 560;
  Fl_Double_Window win(W, H, _("Chat settings"));
  fld::Tabs tabs(10, 10, W - 20, H - 60);
  Params &p = c.params;

  Fl_Group text(10, 40, W - 20, H - 90, _("Text"));
  TextArea sys(20, 70, W - 40, 110, _("Instructions for the model (system prompt):"));
  sys.set(c.system);
  if (!c.character.empty()) {
    sys.set(_("A character chat: the card gives the instructions."));
    sys.ed->deactivate();
  }
  int y = 200, lw = 190, fw = 110;
  auto field = [&](const char *label, double v, bool integer, int col) {
    int x = col == 0 ? 20 + lw : W / 2 + lw - 30;
    Fl_Input *in =
        integer ? (Fl_Input *)new Fl_Int_Input(x, y, fw, 28, label) : new Fl_Float_Input(x, y, fw, 28, label);
    in->value(num_text(v, integer).c_str());
    if (col == 1) y += 36;
    return in;
  };
  lw = 140;
  Fl_Input *max_tokens = field(_("Reply length:"), p.max_tokens > 0 ? p.max_tokens : -1, true, 0);
  Fl_Input *context = field(_("Context:"), p.context > 0 ? p.context : -1, true, 1);
  Fl_Input *temperature = field(_("Temperature:"), p.temperature, false, 0);
  Fl_Input *top_p = field(_("Top P:"), p.top_p, false, 1);
  Fl_Input *top_k = field(_("Top K:"), p.top_k, true, 0);
  Fl_Input *min_p = field(_("Min P:"), p.min_p, false, 1);
  Fl_Input *rep_pen = field(_("Repetition penalty:"), p.rep_pen, false, 0);
  Fl_Choice *effort = new Fl_Choice(W / 2 + lw - 30, y, fw, 28, _("Effort:"));
  effort->add(fld::Menu::text(_("Default")).c_str());
  const char *efforts[] = {"low", "medium", "high", "xhigh", "max"};
  for (auto e : efforts) effort->add(e);
  effort->value(0);
  for (int i = 0; i < 5; i++)
    if (p.effort == efforts[i]) effort->value(i + 1);
  if (!b || b->type != Type::Anthropic) effort->deactivate();
  y += 44;
  Fl_Box *hint = new Fl_Box(20, y, W - 40, 80,
                            _("Leave a box empty for the service's own setting. Lengths are in tokens (about ¾ of a "
                              "word); Context is how much of the chat is sent. Claude takes no temperature: Effort "
                              "sets how hard it thinks."));
  hint->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT | FL_ALIGN_TOP | FL_ALIGN_WRAP);
  hint->labelcolor(fld::palette().fg_dim);
  hint->labelsize(FL_NORMAL_SIZE - 1);
  text.end();

  Fl_Group media(10, 40, W - 20, H - 90, _("Pictures and sound"));
  y = 60;
  Fl_Input *width = field(_("Width:"), p.width > 0 ? p.width : -1, true, 0);
  Fl_Input *height = field(_("Height:"), p.height > 0 ? p.height : -1, true, 1);
  Fl_Input *steps = field(_("Steps:"), p.steps > 0 ? p.steps : -1, true, 0);
  Fl_Input *cfg = field(_("Guidance (CFG):"), p.cfg > 0 ? p.cfg : -1, false, 1);
  Fl_Input *seed = field(_("Seed:"), p.seed >= 0 ? (double)p.seed : -1, true, 0);
  Fl_Input *count = field(_("How many:"), p.count > 1 ? p.count : -1, true, 1);
  Fl_Input *denoise = field(_("Change strength:"), p.denoise, false, 0);
  Fl_Input *seconds = field(_("Music length (s):"), p.seconds, false, 1);
  Fl_Input *sampler = new Fl_Input(20 + lw, y, fw, 28, _("Sampler:"));
  sampler->value(p.sampler.c_str());
  Fl_Input *voice = new Fl_Input(W / 2 + lw - 30, y, fw, 28, _("Voice:"));
  voice->value(p.voice.c_str());
  y += 44;
  TextArea negative(20, y + 20, W - 40, 90, _("Leave out of pictures (negative prompt):"));
  negative.set(p.negative);
  Fl_Box *mh = new Fl_Box(20, y + 120, W - 40, 60,
                          _("An empty seed picks one at random. Attach a picture to change it instead of starting "
                            "from nothing; Change strength says how much (0 to 1)."));
  mh->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT | FL_ALIGN_TOP | FL_ALIGN_WRAP);
  mh->labelcolor(fld::palette().fg_dim);
  mh->labelsize(FL_NORMAL_SIZE - 1);
  media.end();

  Fl_Group story(10, 40, W - 20, H - 90, _("Story"));
  TextArea memory(20, 70, W - 40, 120, _("Memory (always sent with the instructions):"));
  memory.set(c.memory);
  TextArea note(20, 220, W - 40, 100, _("Author's note (sent close to the end of the chat):"));
  note.set(c.note);
  Fl_Int_Input *depth = new Fl_Int_Input(20 + 250, 330, 70, 28, _("Messages from the end:"));
  depth->value(std::to_string(c.note_depth).c_str());
  Fl_Check_Button *trim = new Fl_Check_Button(20, 366, W - 40, 26, _("Cut a reply's unfinished last sentence"));
  trim->value(c.trim_sentences);
  Fl_Box *sh = new Fl_Box(20, 400, W - 40, 80,
                          _("Memory holds what the model must not forget: the story so far, facts, the setting. "
                            "The author's note steers what comes next (\"Write in the style of a mystery novel\"); "
                            "near the end of the chat it weighs more."));
  sh->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT | FL_ALIGN_TOP | FL_ALIGN_WRAP);
  sh->labelcolor(fld::palette().fg_dim);
  sh->labelsize(FL_NORMAL_SIZE - 1);
  story.end();

  Fl_Group you(10, 40, W - 20, H - 90, _("You"));
  Fl_Input *pname = new Fl_Input(20 + 140, 60, 240, 28, _("Your name:"));
  pname->value(s.persona.name.c_str());
  TextArea pdesc(20, 120, W - 40, 160, _("About you (characters are told this):"));
  pdesc.set(s.persona.description);
  Fl_Input *ppic = new Fl_Input(20 + 140, 292, W - 40 - 140 - 110, 28, _("Your picture:"));
  ppic->value(s.persona.picture.c_str());
  Fl_Button *pchoose = new Fl_Button(W - 20 - 100, 292, 100, 28, _("Choose…"));
  pchoose->callback(
      [](Fl_Widget *, void *d) {
        fld::FileDialogOptions o;
        o.title = _("Your picture");
        o.filters = {{_("Pictures"), {"*.png", "*.jpg", "*.jpeg", "*.webp", "*.gif", "*.svg"}, {}}};
        auto r = fld::run_file_dialog(o);
        if (r.ok && !r.paths.empty()) ((Fl_Input *)d)->value(r.paths[0].c_str());
      },
      ppic);
  Fl_Box *yh = new Fl_Box(20, 330, W - 40, 60,
                          _("These are used in every character chat, in place of {{user}}. The picture is shown "
                            "beside your messages."));
  yh->align(FL_ALIGN_INSIDE | FL_ALIGN_LEFT | FL_ALIGN_TOP | FL_ALIGN_WRAP);
  yh->labelcolor(fld::palette().fg_dim);
  you.end();
  tabs.end();

  Fl_Button cancel(W - 230, H - 42, 105, 30, _("Cancel"));
  fld::ReturnButton save(W - 115, H - 42, 105, 30, _("Save"));
  cancel.callback([](Fl_Widget *w, void *) { w->window()->hide(); });
  save.callback(
      [](Fl_Widget *w, void *d) {
        *(bool *)d = true;
        w->window()->hide();
      },
      &ok);
  win.end();
  run_modal(&win);
  if (ok) {
    if (c.character.empty()) c.system = sys.get();
    p.max_tokens = (int)num_value(max_tokens, 0);
    p.context = (int)num_value(context, 0);
    p.temperature = num_value(temperature, -1);
    p.top_p = num_value(top_p, -1);
    p.top_k = (int)num_value(top_k, -1);
    p.min_p = num_value(min_p, -1);
    p.rep_pen = num_value(rep_pen, -1);
    p.effort = effort->value() > 0 ? efforts[effort->value() - 1] : "";
    p.width = (int)num_value(width, 0);
    p.height = (int)num_value(height, 0);
    p.steps = (int)num_value(steps, 0);
    p.cfg = num_value(cfg, 0);
    p.seed = (long long)num_value(seed, -1);
    p.count = std::max(1, (int)num_value(count, 1));
    p.denoise = std::min(1.0, std::max(0.0, num_value(denoise, 0.6)));
    p.seconds = num_value(seconds, 30);
    p.sampler = fld::trim(sampler->value());
    p.voice = fld::trim(voice->value());
    p.negative = negative.get();
    s.persona.name = fld::trim(pname->value());
    s.persona.description = pdesc.get();
    s.persona.picture = fld::trim(ppic->value());
    c.memory = memory.get();
    c.note = note.get();
    c.note_depth = std::max(0, std::min(100, (int)num_value(depth, 4)));
    c.trim_sentences = trim->value();
    save_settings(s, settings_path());
  }
  for (TextArea *t : {&sys, &negative, &pdesc, &memory, &note}) {
    t->ed->buffer(nullptr);
    delete t->buf;
  }
  return ok;
}

// ---- character cards ------------------------------------------------------------

std::string picture_png(const std::string &path) {
  std::string bytes;
  if (fld::extension(path) == "png" && fld::read_file(path, bytes, 32u << 20) && bytes.compare(0, 4, "\x89PNG") == 0) {
    int w, h;
    if (png_size(bytes, w, h) && h <= 1536) return bytes;
  }
  Fl_Image *img = fld::load_image(path);
  if (!img || img->w() <= 0) {
    delete img;
    return "";
  }
  if (img->h() > 1024) {
    Fl_Image *s = img->copy(img->w() * 1024 / img->h(), 1024);
    delete img;
    img = s;
  }
  Fl_RGB_Image *rgb = dynamic_cast<Fl_RGB_Image *>(img);
  std::string out;
  if (rgb) {
    std::string tmp = private_tmp_dir() + "/avatar-" + new_id() + ".png";
    // a scaled copy may not have been drawn yet: give it its pixels
    Fl_RGB_Image *flat = (Fl_RGB_Image *)rgb->copy(rgb->w(), rgb->h());
    if (fl_write_png(tmp.c_str(), flat) == 0) fld::read_file(tmp, out, 64u << 20);
    unlink(tmp.c_str());
    delete flat;
  }
  delete img;
  return out;
}

namespace {

struct CardEd {
  Card *card;
  std::string png;
  Fl_Box *pic;
  Fl_Image *shown = nullptr;
  Fl_Hold_Browser *lore;
  Fl_Input *lore_keys, *lore_name;
  TextArea *lore_text;
  fld::CheckButton *lore_on, *lore_always;
  std::vector<LoreEntry> book;
  int lore_sel = -1;
  bool loading = false;

  void show_pic() {
    delete shown;
    shown = nullptr;
    if (!png.empty()) {
      Fl_PNG_Image img(nullptr, (const unsigned char *)png.data(), (int)png.size());
      if (img.w() > 0) {
        double sc = std::min(150.0 / img.w(), 200.0 / img.h());
        shown = img.copy(std::max(1, (int)(img.w() * sc)), std::max(1, (int)(img.h() * sc)));
      }
    }
    pic->image(shown);
    pic->label(shown ? nullptr : _("No picture"));
    pic->redraw();
  }

  void fill_lore() {
    lore->clear();
    for (auto &e : book) {
      std::string l = !e.comment.empty() ? e.comment : fld::join(e.keys, ", ");
      if (l.empty()) l = _("(no keys)");
      lore->add(((e.enabled ? "" : _("(off) ")) + l).c_str());
    }
    if (lore_sel >= 0) lore->select(lore_sel + 1);
  }

  void show_lore() {
    loading = true;
    bool have = lore_sel >= 0 && lore_sel < (int)book.size();
    for (Fl_Widget *w : std::initializer_list<Fl_Widget *>{lore_keys, lore_name, lore_text->ed, lore_on, lore_always})
      have ? w->activate() : w->deactivate();
    if (have) {
      LoreEntry &e = book[lore_sel];
      lore_keys->value(fld::join(e.keys, ", ").c_str());
      lore_name->value(e.comment.c_str());
      lore_text->set(e.content);
      lore_on->value(e.enabled);
      lore_always->value(e.constant);
    } else {
      lore_keys->value("");
      lore_name->value("");
      lore_text->set("");
    }
    loading = false;
  }

  void store_lore() {
    if (loading || lore_sel < 0 || lore_sel >= (int)book.size()) return;
    LoreEntry &e = book[lore_sel];
    e.keys.clear();
    for (auto &k : fld::split(lore_keys->value(), ','))
      if (!fld::trim(k).empty()) e.keys.push_back(fld::trim(k));
    e.comment = fld::trim(lore_name->value());
    e.content = lore_text->get();
    e.enabled = lore_on->value();
    e.constant = lore_always->value();
  }
};

} // namespace

bool card_dialog(Card &card, std::string &png, bool is_new) {
  bool ok = false;
  CardEd d;
  d.card = &card;
  d.png = png;
  d.book = card.book;
  const int W = 720, H = 620, TW = W - 200;
  Fl_Double_Window win(W, H, is_new ? _("New character") : _("Character"));
  d.pic = new Fl_Box(TW + 25, 40, 160, 210);
  d.pic->box(FL_THIN_DOWN_BOX);
  Fl_Button *choose = new Fl_Button(TW + 25, 258, 160, 28, _("Choose picture…"));
  choose->callback(
      [](Fl_Widget *, void *p) {
        CardEd *d = (CardEd *)p;
        fld::FileDialogOptions o;
        o.title = _("The character's picture");
        o.filters = {{_("Pictures"), {"*.png", "*.jpg", "*.jpeg", "*.gif", "*.bmp", "*.svg"}, {}}};
        auto r = fld::run_file_dialog(o);
        if (!r.ok || r.paths.empty()) return;
        std::string png = picture_png(r.paths[0]);
        if (png.empty())
          fl_alert("%s", _("The picture could not be read."));
        else {
          d->png = png;
          d->show_pic();
        }
      },
      &d);
  Fl_Button *nopic = new Fl_Button(TW + 25, 292, 160, 28, _("No picture"));
  nopic->callback(
      [](Fl_Widget *, void *p) {
        ((CardEd *)p)->png.clear();
        ((CardEd *)p)->show_pic();
      },
      &d);

  fld::Tabs tabs(10, 10, TW, H - 60);
  Fl_Group g1(10, 40, TW, H - 90, _("Character"));
  Fl_Input name(100, 52, TW - 100, 28, _("Name:"));
  name.value(card.name.c_str());
  TextArea desc(20, 106, TW - 20, 170, _("Description ({{char}} and {{user}} stand for the names):"));
  desc.set(card.description);
  TextArea pers(20, 300, TW - 20, 60, _("Personality:"));
  pers.set(card.personality);
  TextArea scen(20, 384, TW - 20, 60, _("Scenario:"));
  scen.set(card.scenario);
  TextArea first(20, 468, TW - 20, 82, _("First message:"));
  first.set(card.first_mes);
  g1.end();

  Fl_Group g2(10, 40, TW, H - 90, _("More"));
  TextArea alts(20, 70, TW - 20, 100, _("Other first messages (one per block, between lines of ---):"));
  alts.set(fld::join(card.alternate_greetings, "\n---\n"));
  TextArea ex(20, 194, TW - 20, 100, _("Example messages (each starting with <START>):"));
  ex.set(card.mes_example);
  TextArea sysp(20, 318, TW - 20, 70, _("System prompt ({{original}}: the app's own):"));
  sysp.set(card.system_prompt);
  TextArea post(20, 412, TW - 20, 60, _("After the chat (post-history instructions):"));
  post.set(card.post_history_instructions);
  Fl_Input tags(110, 482, TW - 110, 28, _("Tags:"));
  tags.value(fld::join(card.tags, ", ").c_str());
  Fl_Input creator(110, 516, TW - 110, 28, _("Made by:"));
  creator.value(card.creator.c_str());
  g2.end();

  Fl_Group g3(10, 40, TW, H - 90, _("Lorebook"));
  d.lore = new Fl_Hold_Browser(20, 52, 180, H - 150);
  d.lore->format_char(0);
  d.lore->callback(
      [](Fl_Widget *w, void *p) {
        CardEd *d = (CardEd *)p;
        d->store_lore();
        d->lore_sel = ((Fl_Hold_Browser *)w)->value() - 1;
        d->show_lore();
      },
      &d);
  Fl_Button *ladd = new Fl_Button(20, H - 92, 86, 28, _("Add"));
  ladd->callback(
      [](Fl_Widget *, void *p) {
        CardEd *d = (CardEd *)p;
        d->store_lore();
        d->book.push_back(LoreEntry());
        d->lore_sel = (int)d->book.size() - 1;
        d->fill_lore();
        d->show_lore();
        d->lore_keys->take_focus();
      },
      &d);
  Fl_Button *ldel = new Fl_Button(114, H - 92, 86, 28, _("Remove"));
  ldel->callback(
      [](Fl_Widget *, void *p) {
        CardEd *d = (CardEd *)p;
        if (d->lore_sel < 0 || d->lore_sel >= (int)d->book.size()) return;
        d->book.erase(d->book.begin() + d->lore_sel);
        d->lore_sel = std::min(d->lore_sel, (int)d->book.size() - 1);
        d->fill_lore();
        d->show_lore();
      },
      &d);
  int lx = 210, lwid = TW - lx;
  d.lore_name = new Fl_Input(lx + 60, 52, lwid - 60, 28, _("Name:"));
  d.lore_keys = new Fl_Input(lx + 60, 88, lwid - 60, 28, _("Keys:"));
  d.lore_keys->tooltip(_("Words that bring this entry in, separated by commas"));
  d.lore_text = new TextArea(lx, 140, lwid, 280, _("What the model is told when a key comes up:"));
  d.lore_on = new fld::CheckButton(lx, 430, 120, 24, _("On"));
  d.lore_always = new fld::CheckButton(lx + 120, 430, 200, 24, _("Always (no keys needed)"));
  for (Fl_Widget *w : std::initializer_list<Fl_Widget *>{d.lore_name, d.lore_keys, d.lore_on, d.lore_always}) {
    w->when(FL_WHEN_CHANGED);
    w->callback(
        [](Fl_Widget *, void *p) {
          CardEd *d = (CardEd *)p;
          d->store_lore();
          d->fill_lore();
        },
        &d);
  }
  g3.end();
  tabs.end();

  Fl_Menu_Button exp(10, H - 42, 110, 30, _("Export"));
  exp.add(fld::Menu::text(_("As a PNG card…")).c_str());
  exp.add(fld::Menu::text(_("As JSON…")).c_str());
  Fl_Button cancel(W - 230, H - 42, 105, 30, _("Cancel"));
  fld::ReturnButton save(W - 115, H - 42, 105, 30, _("Save"));
  cancel.callback([](Fl_Widget *w, void *) { w->window()->hide(); });
  save.callback(
      [](Fl_Widget *w, void *p) {
        *(bool *)p = true;
        w->window()->hide();
      },
      &ok);

  // what the boxes hold, as a card
  auto collect = [&]() {
    d.store_lore();
    Card c = card;
    c.name = fld::trim(name.value());
    c.description = desc.get();
    c.personality = pers.get();
    c.scenario = scen.get();
    c.first_mes = first.get();
    c.alternate_greetings.clear();
    std::string a = alts.get(), cur;
    for (auto &line : fld::split(a + "\n---", '\n', true)) {
      if (fld::trim(line) == "---") {
        if (!fld::trim(cur).empty()) c.alternate_greetings.push_back(fld::trim(cur));
        cur.clear();
      } else {
        cur += (cur.empty() ? "" : "\n") + line;
      }
    }
    c.mes_example = ex.get();
    c.system_prompt = sysp.get();
    c.post_history_instructions = post.get();
    c.tags.clear();
    for (auto &t : fld::split(tags.value(), ','))
      if (!fld::trim(t).empty()) c.tags.push_back(fld::trim(t));
    c.creator = fld::trim(creator.value());
    c.book = d.book;
    return c;
  };
  struct ExportCtx {
    std::function<Card()> collect;
    CardEd *d;
  } ectx{collect, &d};
  exp.callback(
      [](Fl_Widget *w, void *p) {
        ExportCtx *e = (ExportCtx *)p;
        bool as_png = ((Fl_Menu_Button *)w)->value() == 0;
        Card c = e->collect();
        if (as_png && e->d->png.empty()) {
          fl_alert("%s", _("Choose a picture first: a PNG card is a picture with the character in it."));
          return;
        }
        fld::FileDialogOptions o;
        o.mode = fld::FileDialogOptions::SAVE;
        o.title = _("Export the character");
        o.name = slug(c.name) + (as_png ? ".png" : ".json");
        auto r = fld::run_file_dialog(o);
        if (!r.ok || r.paths.empty()) return;
        std::string data = as_png ? card_to_png(e->d->png, c) : card_to_json(c, false);
        if (!fld::write_file(r.paths[0], data)) fl_alert("%s", _("The file could not be written."));
      },
      &ectx);
  win.end();
  d.fill_lore();
  d.show_lore();
  d.show_pic();
  for (;;) {
    ok = false;
    run_modal(&win);
    if (!ok) break;
    Card c = collect();
    if (c.name.empty()) {
      fl_alert("%s", _("Give the character a name."));
      continue;
    }
    card = c;
    png = d.png;
    break;
  }
  delete d.shown;
  for (TextArea *t : {&desc, &pers, &scen, &first, &alts, &ex, &sysp, &post, d.lore_text}) {
    t->ed->buffer(nullptr);
    delete t->buf;
  }
  delete d.lore_text;
  return ok;
}

} // namespace aichat
