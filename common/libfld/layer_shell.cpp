// wlr-layer-shell for FLTK windows (see fld/layer_shell.h).
//
// How it works: FLTK 1.4 gives a borderless top-level window its role with
// xdg_wm_base.get_xdg_surface and xdg_surface.get_toplevel, which, like
// every request, go through libwayland-client's wl_proxy_marshal_flags().
// This file defines that function too, and programs linking fld-layer
// export it (--export-dynamic-symbol), so FLTK's calls come here first. All
// of them go on to libwayland unchanged except while show_as_layer() shows
// a window:
//  - get_xdg_surface on its wl_surface makes a zwlr_layer_surface_v1
//    instead, and FLTK gets a stand-in for the xdg_surface;
//  - get_toplevel on the stand-in gives a second stand-in;
//  - requests on the stand-ins are translated (ack_configure, the size)
//    or dropped (title, min/max size, ...);
//  - the layer surface's configure events go to the listeners FLTK set on
//    the stand-ins, as an xdg_toplevel.configure plus xdg_surface.configure;
//  - FLTK's menus and tooltips (xdg_popups whose parent is the stand-in)
//    get no parent and are made popups of the layer surface;
//  - any other request naming a stand-in (xdg_toplevel.set_parent of a
//    dialog) gets null instead, or is dropped.
//
// The stand-ins are real wl_region objects (the compositor never sends
// them events) that the client side knows by the xdg interfaces: a
// client-side-only proxy would take an object id the compositor never saw,
// and the next object the program creates would then be a protocol error.
// Their destroy requests are opcode 0 like wl_region.destroy, so they go
// through as they are.
#include "fld/layer_shell.h"

#include <FL/Fl.H>
#include <FL/Fl_Window.H>
#include <FL/platform.H>

#include <algorithm>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

#if defined(FLTK_USE_WAYLAND)
#include <dlfcn.h>
#include <wayland-client.h>
#define namespace namespace_ // an argument name in the generated C header
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace
#include "xdg-shell-client-protocol.h"
#define FLD_LAYER_WAYLAND 1
#endif

#ifdef FLD_LAYER_WAYLAND

namespace {

struct LayerWin {
  Fl_Window *win = nullptr;
  fld::LayerConfig cfg;
  wl_surface *surface = nullptr;
  zwlr_layer_surface_v1 *layer = nullptr;
  wl_proxy *fake_surface = nullptr;  // FLTK's "xdg_surface"
  wl_proxy *fake_toplevel = nullptr; // FLTK's "xdg_toplevel"
  int asked_w = -1, asked_h = -1;    // last set_size
};

// other threads may send requests too (EGL, a decoder); recursive because
// the layer requests made here come back through the interposer
std::recursive_mutex g_lock;

std::vector<LayerWin *> g_wins;
LayerWin *g_pending = nullptr; // the window show_as_layer() is showing
zwlr_layer_shell_v1 *g_shell = nullptr;
uint32_t g_shell_version = 0;
bool g_tried = false;

const int kMaxArgs = 20; // WL_CLOSURE_MAX_ARGS

const wl_interface *proxy_interface(wl_proxy *p) {
  // wl_proxy_get_interface() is new in wayland 1.24; before it the first
  // member of a wl_proxy (its wl_object) is the interface pointer, a layout
  // that has not changed since wayland 1.0
  using Fn = const wl_interface *(*)(wl_proxy *);
  static Fn fn = (Fn)dlsym(RTLD_DEFAULT, "wl_proxy_get_interface");
  if (fn) return fn(p);
  return *(const wl_interface *const *)p;
}

bool is(wl_proxy *p, const char *iface) {
  return p && !strcmp(proxy_interface(p)->name, iface);
}

LayerWin *owner_of_standin(const void *p) {
  if (!p) return nullptr;
  for (LayerWin *lw : g_wins)
    if (p == lw->fake_surface || p == lw->fake_toplevel) return lw;
  return nullptr;
}

wl_proxy *forward(wl_proxy *proxy, uint32_t opcode, const wl_interface *iface, uint32_t version,
                  uint32_t flags, wl_argument *args) {
  return wl_proxy_marshal_array_flags(proxy, opcode, iface, version, flags, args);
}

// a wl_region the client side calls by `iface`
wl_proxy *make_standin(const wl_interface *iface, uint32_t version) {
  wl_compositor *comp = fl_wl_compositor();
  if (!comp) return nullptr;
  wl_argument a[1];
  a[0].n = 0;
  return wl_proxy_marshal_array_flags((wl_proxy *)comp, WL_COMPOSITOR_CREATE_REGION, iface, version, 0, a);
}

bool stretched_x(unsigned a) {
  return (a & fld::LayerConfig::AnchorLeft) && (a & fld::LayerConfig::AnchorRight);
}
bool stretched_y(unsigned a) {
  return (a & fld::LayerConfig::AnchorTop) && (a & fld::LayerConfig::AnchorBottom);
}

void ask_size(LayerWin *lw, int w, int h) {
  if (!lw->layer) return;
  if (stretched_x(lw->cfg.anchor)) w = 0;
  if (stretched_y(lw->cfg.anchor)) h = 0;
  if (w == lw->asked_w && h == lw->asked_h) return;
  lw->asked_w = w;
  lw->asked_h = h;
  zwlr_layer_surface_v1_set_size(lw->layer, w, h);
}

void apply_config(LayerWin *lw) {
  zwlr_layer_surface_v1 *l = lw->layer;
  if (!l) return;
  const fld::LayerConfig &c = lw->cfg;
  zwlr_layer_surface_v1_set_anchor(l, c.anchor & fld::LayerConfig::AnchorAll);
  zwlr_layer_surface_v1_set_exclusive_zone(l, c.exclusive_zone);
  zwlr_layer_surface_v1_set_margin(l, c.margin_top, c.margin_right, c.margin_bottom, c.margin_left);
  uint32_t kbd = c.keyboard;
  if (kbd == fld::LayerConfig::KeyboardOnDemand && g_shell_version < 4) kbd = 0; // a bool before v4
  zwlr_layer_surface_v1_set_keyboard_interactivity(l, kbd);
  ask_size(lw, lw->win->w(), lw->win->h());
}

void forget(LayerWin *lw) {
  if (lw->fake_surface || lw->fake_toplevel || lw->layer || lw == g_pending) return;
  g_wins.erase(std::remove(g_wins.begin(), g_wins.end(), lw), g_wins.end());
  delete lw;
}

void destroy_layer(LayerWin *lw) {
  if (lw->layer) zwlr_layer_surface_v1_destroy(lw->layer);
  lw->layer = nullptr;
}

// ---- the layer surface's events, passed on to FLTK ----

void layer_configure(void *data, zwlr_layer_surface_v1 *layer, uint32_t serial, uint32_t w, uint32_t h) {
  LayerWin *lw = (LayerWin *)data;
  if (lw->fake_toplevel) {
    auto *tl = (const xdg_toplevel_listener *)wl_proxy_get_listener(lw->fake_toplevel);
    if (tl && tl->configure) {
      wl_array states;
      wl_array_init(&states);
      tl->configure(wl_proxy_get_user_data(lw->fake_toplevel), (xdg_toplevel *)lw->fake_toplevel,
                    (int32_t)w, (int32_t)h, &states);
      wl_array_release(&states);
    }
  }
  auto *sl = lw->fake_surface ? (const xdg_surface_listener *)wl_proxy_get_listener(lw->fake_surface) : nullptr;
  if (sl && sl->configure) // FLTK acks (through the stand-in) and draws
    sl->configure(wl_proxy_get_user_data(lw->fake_surface), (xdg_surface *)lw->fake_surface, serial);
  else
    zwlr_layer_surface_v1_ack_configure(layer, serial);
}

void reshow_cb(void *data) {
  Fl_Widget_Tracker *t = (Fl_Widget_Tracker *)data;
  Fl_Window *win = t->deleted() ? nullptr : (Fl_Window *)t->widget();
  delete t;
  if (!win) return;
  LayerWin *lw = nullptr;
  for (LayerWin *l : g_wins)
    if (l->win == win) lw = l;
  if (!lw) return;
  fld::LayerConfig cfg = lw->cfg;
  if (cfg.on_closed) {
    cfg.on_closed(win);
    return;
  }
  win->hide();
  if (!fld::show_as_layer(win, cfg)) win->show();
}

void layer_closed(void *data, zwlr_layer_surface_v1 *) {
  LayerWin *lw = (LayerWin *)data;
  destroy_layer(lw);
  // not at once: with no output left the compositor closes a new one again
  Fl::add_timeout(0.5, reshow_cb, new Fl_Widget_Tracker(lw->win));
}

const zwlr_layer_surface_v1_listener kLayerListener = {layer_configure, layer_closed};

// ---- requests ----

wl_proxy *begin_layer(LayerWin *lw, wl_surface *surface, const wl_interface *iface, uint32_t version) {
  lw->surface = surface;
  lw->layer = zwlr_layer_shell_v1_get_layer_surface(g_shell, surface, nullptr, (uint32_t)lw->cfg.layer,
                                                    lw->cfg.ns ? lw->cfg.ns : "fldesktop");
  zwlr_layer_surface_v1_add_listener(lw->layer, &kLayerListener, lw);
  apply_config(lw);
  lw->fake_surface = make_standin(iface, version);
  return lw->fake_surface;
}

wl_proxy *standin_request(LayerWin *lw, wl_proxy *proxy, uint32_t opcode, const wl_interface *iface,
                          uint32_t version, uint32_t flags, wl_argument *args) {
  if (proxy == lw->fake_surface) {
    switch (opcode) {
    case XDG_SURFACE_DESTROY:
      destroy_layer(lw); // before FLTK destroys the wl_surface
      forward(proxy, opcode, iface, version, flags, args); // wl_region.destroy
      lw->fake_surface = nullptr;
      forget(lw);
      return nullptr;
    case XDG_SURFACE_GET_TOPLEVEL:
      lw->fake_toplevel = make_standin(iface, version);
      return lw->fake_toplevel;
    case XDG_SURFACE_SET_WINDOW_GEOMETRY:
      ask_size(lw, args[2].i, args[3].i); // FLTK resized the window
      return nullptr;
    case XDG_SURFACE_ACK_CONFIGURE:
      if (lw->layer) zwlr_layer_surface_v1_ack_configure(lw->layer, args[0].u);
      return nullptr;
    default:
      return nullptr;
    }
  }
  if (opcode == XDG_TOPLEVEL_DESTROY) {
    forward(proxy, opcode, iface, version, flags, args);
    lw->fake_toplevel = nullptr;
    forget(lw);
  }
  return nullptr; // title, app id, sizes, states, moves: no meaning here
}

wl_proxy *marshal(wl_proxy *proxy, uint32_t opcode, const wl_interface *iface, uint32_t version, uint32_t flags,
                  wl_argument *args, const char *types, const bool *nullable, int n) {
  std::lock_guard<std::recursive_mutex> hold(g_lock);
  if (g_wins.empty()) return forward(proxy, opcode, iface, version, flags, args);

  if (LayerWin *lw = owner_of_standin(proxy))
    return standin_request(lw, proxy, opcode, iface, version, flags, args);

  if (g_pending && !g_pending->fake_surface && opcode == XDG_WM_BASE_GET_XDG_SURFACE && n >= 2 &&
      is(proxy, "xdg_wm_base"))
    return begin_layer(g_pending, (wl_surface *)args[1].o, iface, version);

  if (opcode == XDG_SURFACE_GET_POPUP && n >= 3 && is(proxy, "xdg_surface")) {
    if (LayerWin *lw = owner_of_standin(args[1].o)) {
      args[1].o = nullptr; // the layer surface becomes the parent instead
      wl_proxy *popup = forward(proxy, opcode, iface, version, flags, args);
      if (popup && lw->layer) zwlr_layer_surface_v1_get_popup(lw->layer, (xdg_popup *)popup);
      return popup;
    }
  }

  for (int i = 0; i < n; i++) {
    if (types[i] != 'o' || !owner_of_standin(args[i].o)) continue;
    if (nullable[i]) {
      args[i].o = nullptr;
      continue;
    }
    if (flags & WL_MARSHAL_FLAG_DESTROY) wl_proxy_destroy(proxy);
    return nullptr; // can't name a stand-in to the compositor: drop it
  }
  return forward(proxy, opcode, iface, version, flags, args);
}

void reg_global(void *, wl_registry *reg, uint32_t name, const char *iface, uint32_t version) {
  if (!strcmp(iface, zwlr_layer_shell_v1_interface.name) && !g_shell) {
    g_shell_version = std::min<uint32_t>(version, 4);
    g_shell = (zwlr_layer_shell_v1 *)wl_registry_bind(reg, name, &zwlr_layer_shell_v1_interface, g_shell_version);
  }
}
void reg_remove(void *, wl_registry *, uint32_t) {}
const wl_registry_listener kRegistry = {reg_global, reg_remove};

LayerWin *find(const Fl_Window *win) {
  for (LayerWin *lw : g_wins)
    if (lw->win == win && lw->fake_surface) return lw;
  return nullptr;
}

} // namespace

// The interposer. Its arguments are unpacked by the request's signature,
// as libwayland does, and passed on with wl_proxy_marshal_array_flags().
extern "C" __attribute__((visibility("default"))) wl_proxy *
wl_proxy_marshal_flags(wl_proxy *proxy, uint32_t opcode, const wl_interface *iface, uint32_t version,
                       uint32_t flags, ...) {
  wl_argument args[kMaxArgs];
  char types[kMaxArgs];
  bool nullable[kMaxArgs];
  int n = 0;
  bool opt = false;
  const char *sig = proxy_interface(proxy)->methods[opcode].signature;
  va_list ap;
  va_start(ap, flags);
  for (const char *s = sig; *s && n < kMaxArgs; s++) {
    switch (*s) {
    case '?': opt = true; continue;
    case 'i': args[n].i = va_arg(ap, int32_t); break;
    case 'u': args[n].u = va_arg(ap, uint32_t); break;
    case 'f': args[n].f = va_arg(ap, wl_fixed_t); break;
    case 's': args[n].s = va_arg(ap, const char *); break;
    case 'o': args[n].o = va_arg(ap, wl_object *); break;
    case 'n': args[n].o = va_arg(ap, wl_object *); break;
    case 'a': args[n].a = va_arg(ap, wl_array *); break;
    case 'h': args[n].h = va_arg(ap, int32_t); break;
    default: continue; // the since-version digits
    }
    types[n] = *s;
    nullable[n] = opt;
    opt = false;
    n++;
  }
  va_end(ap);
  return marshal(proxy, opcode, iface, version, flags, args, types, nullable, n);
}

#endif // FLD_LAYER_WAYLAND

namespace fld {

bool layer_shell_available() {
#ifdef FLD_LAYER_WAYLAND
  if (g_tried) return g_shell != nullptr;
  g_tried = true;
  const char *off = getenv("FLD_NO_LAYER_SHELL");
  if (off && *off && strcmp(off, "0") != 0) return false;
  fl_open_display();
  wl_display *dpy = fl_wl_display();
  if (!dpy) return false;
  wl_registry *reg = wl_display_get_registry(dpy);
  wl_registry_add_listener(reg, &kRegistry, nullptr);
  wl_display_roundtrip(dpy);
  wl_registry_destroy(reg);
  return g_shell != nullptr;
#else
  return false;
#endif
}

bool show_as_layer(Fl_Window *win, const LayerConfig &cfg) {
#ifdef FLD_LAYER_WAYLAND
  if (!win || win->parent() || !layer_shell_available()) return false;
  if (LayerWin *old = find(win)) {
    if (old->layer) return true; // already one
  }
  if (win->shown()) win->hide(); // a surface's role can't change
  win->border(0);
  std::lock_guard<std::recursive_mutex> hold(g_lock);
  LayerWin *lw = new LayerWin;
  lw->win = win;
  lw->cfg = cfg;
  g_wins.push_back(lw);
  g_pending = lw;
  win->show();
  g_pending = nullptr;
  if (!lw->fake_surface) { // FLTK did something else (X11?): an ordinary window then
    forget(lw);
    return false;
  }
  return true;
#else
  (void)win;
  (void)cfg;
  return false;
#endif
}

bool is_layer(const Fl_Window *win) {
#ifdef FLD_LAYER_WAYLAND
  LayerWin *lw = find(win);
  return lw && lw->layer;
#else
  (void)win;
  return false;
#endif
}

void layer_update(Fl_Window *win, const LayerConfig &cfg) {
#ifdef FLD_LAYER_WAYLAND
  LayerWin *lw = find(win);
  if (!lw || !lw->layer) return;
  LayerConfig keep = lw->cfg;
  lw->cfg = cfg;
  lw->cfg.layer = keep.layer;
  lw->cfg.ns = keep.ns;
  lw->asked_w = lw->asked_h = -1;
  apply_config(lw);
  wl_surface_commit(lw->surface);
  wl_display_flush(fl_wl_display());
#else
  (void)win;
  (void)cfg;
#endif
}

} // namespace fld
