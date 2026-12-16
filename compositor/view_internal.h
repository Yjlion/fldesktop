/* fl-wm: what view.c, view_state.c, view_place.c, view_xdg.c,
 * view_protocols.c and view_layout.c share (not for the rest of fl-wm) */
#pragma once
#include <stdbool.h>
#include "server.h"

int deco_top(struct flwm_view *v);  /* title bar + border, 0 without decorations */
int deco_side(struct flwm_view *v); /* the border */
bool is_x11(struct flwm_view *view);
/* the content geometry relative to the surface */
void content_geometry(struct flwm_view *view, struct wlr_box *geo);
/* box: the outer frame (decorations included) */
void apply_box(struct flwm_view *view, struct wlr_box *box);
struct flwm_view *view_parent(struct flwm_view *view);

/* view_layout.c: the window rules and the last session's places, when a
 * window first maps; may change maximized, fullscreen and focus */
void view_apply_rules(struct flwm_view *view, bool *maximized, bool *fullscreen, bool *focus);
/* view_layout.c: a window rule's opacity, again after a commit */
void view_apply_opacity(struct flwm_view *view);

/* defined in one of view.c, view_state.c, view_place.c, view_xdg.c and
 * view_protocols.c, used in another */
const char *view_title_or(struct flwm_view *view, const char *fallback);
bool view_initialized(struct flwm_view *view);
void view_configure_size(struct flwm_view *view, int w, int h);
void view_set_activated(struct flwm_view *view, bool activated);
void view_send_maximized(struct flwm_view *view, bool maximized);
void view_send_fullscreen(struct flwm_view *view, bool fullscreen);
void view_reconfigure(struct flwm_view *view);
void update_surface_offset(struct flwm_view *view);
void view_detect_role(struct flwm_view *view);
void ftl_update_output(struct flwm_view *view);
bool view_same_client(struct flwm_view *a, struct flwm_view *b);
void release_panel_kept(struct flwm_server *server);
void kde_decoration_apply(struct flwm_server *server, struct wlr_surface *surface);
void server_new_kde_decoration(struct wl_listener *listener, void *data);
void kde_deco_mgr_destroyed(struct wl_listener *listener, void *data);
struct flwm_view *view_from_toplevel(struct flwm_server *server, struct wlr_xdg_toplevel *t);
void place_new_view(struct flwm_view *view);
void server_new_xdg_toplevel(struct wl_listener *listener, void *data);
void server_new_xdg_popup(struct wl_listener *listener, void *data);
void server_new_toplevel_decoration(struct wl_listener *listener, void *data);
void xdg_activation_request(struct wl_listener *listener, void *data);
void set_toplevel_icon(struct wl_listener *listener, void *data);
void fldwin_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id);
