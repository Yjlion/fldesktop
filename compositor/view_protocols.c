/* fl-wm views: foreign toplevels, KDE and xdg decorations, xdg-activation,
 * fld_window_manager_v1 and fld_pointer_tracker_v1 */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <linux/input-event-codes.h>
#include <time.h>
#include <wlr/types/wlr_server_decoration.h>
#include <wlr/types/wlr_xdg_activation_v1.h>
#include "xdg-shell-protocol.h"
#include "fldesktop-window-v1-server-protocol.h"
#include <wlr/util/edges.h>
#include <wlr/util/log.h>

#include "anim.h"
#include "server.h"
#include "popup_place.h"
#include "view_internal.h"
#if FLWM_WLR_AT_LEAST(0, 19)
#include <wlr/types/wlr_xdg_dialog_v1.h>
#include <wlr/types/wlr_xdg_toplevel_icon_v1.h>
#endif

/* ---- foreign toplevel (taskbar) ----------------------------------------- */

static void ftl_request_activate(struct wl_listener *l, void *data) {
	struct flwm_view *view = wl_container_of(l, view, ftl_request_activate);
	wlr_log(WLR_DEBUG, "foreign-toplevel activate request for %s", view_title_or(view, "?"));
	if (view->minimized) view_set_minimized(view, false);
	view_focus(view);
}

static void ftl_request_maximize(struct wl_listener *l, void *data) {
	struct flwm_view *view = wl_container_of(l, view, ftl_request_maximize);
	struct wlr_foreign_toplevel_handle_v1_maximized_event *ev = data;
	view_set_maximized(view, ev->maximized);
}

static void ftl_request_minimize(struct wl_listener *l, void *data) {
	struct flwm_view *view = wl_container_of(l, view, ftl_request_minimize);
	struct wlr_foreign_toplevel_handle_v1_minimized_event *ev = data;
	view_set_minimized(view, ev->minimized);
}

static void ftl_request_fullscreen(struct wl_listener *l, void *data) {
	struct flwm_view *view = wl_container_of(l, view, ftl_request_fullscreen);
	struct wlr_foreign_toplevel_handle_v1_fullscreen_event *ev = data;
	view_set_fullscreen(view, ev->fullscreen);
}

static void ftl_request_close(struct wl_listener *l, void *data) {
	struct flwm_view *view = wl_container_of(l, view, ftl_request_close);
	view_close(view);
}

static void ftl_destroy(struct wl_listener *l, void *data) {
	struct flwm_view *view = wl_container_of(l, view, ftl_destroy);
	wl_list_remove(&view->ftl_request_activate.link);
	wl_list_remove(&view->ftl_request_maximize.link);
	wl_list_remove(&view->ftl_request_minimize.link);
	wl_list_remove(&view->ftl_request_fullscreen.link);
	wl_list_remove(&view->ftl_request_close.link);
	wl_list_remove(&view->ftl_destroy.link);
	view->ftl = NULL;
}

void view_ftl_destroy(struct flwm_view *view) {
	if (!view->ftl) return;
	struct wlr_foreign_toplevel_handle_v1 *h = view->ftl;
	wlr_foreign_toplevel_handle_v1_destroy(h); /* ftl_destroy() clears view->ftl */
	view->ftl = NULL;
}

void view_ftl_create(struct flwm_view *view) {
	/* windows of hidden workspaces are not in the panel's list, nor are
	 * dialogs (a window with a parent: Find, Replace, a file chooser) */
	if (view->ftl || !view->mapped || view->role != FLWM_ROLE_NORMAL || view->no_taskbar ||
			!view_on_current(view) || view_parent(view))
		return;
	view->ftl = wlr_foreign_toplevel_handle_v1_create(view->server->foreign_toplevel_mgr);
	if (!view->ftl) return;
	wlr_foreign_toplevel_handle_v1_set_maximized(view->ftl, view->maximized);
	wlr_foreign_toplevel_handle_v1_set_minimized(view->ftl, view->minimized);
	wlr_foreign_toplevel_handle_v1_set_fullscreen(view->ftl, view->fullscreen);
	wlr_foreign_toplevel_handle_v1_set_activated(view->ftl,
		view_focused(view->server) == view || view->server->panel_kept_active == view);
	if (view_title(view))
		wlr_foreign_toplevel_handle_v1_set_title(view->ftl, view_title(view));
	if (view_app_id(view))
		wlr_foreign_toplevel_handle_v1_set_app_id(view->ftl, view_app_id(view));
	view->ftl_request_activate.notify = ftl_request_activate;
	wl_signal_add(&view->ftl->events.request_activate, &view->ftl_request_activate);
	view->ftl_request_maximize.notify = ftl_request_maximize;
	wl_signal_add(&view->ftl->events.request_maximize, &view->ftl_request_maximize);
	view->ftl_request_minimize.notify = ftl_request_minimize;
	wl_signal_add(&view->ftl->events.request_minimize, &view->ftl_request_minimize);
	view->ftl_request_fullscreen.notify = ftl_request_fullscreen;
	wl_signal_add(&view->ftl->events.request_fullscreen, &view->ftl_request_fullscreen);
	view->ftl_request_close.notify = ftl_request_close;
	wl_signal_add(&view->ftl->events.request_close, &view->ftl_request_close);
	view->ftl_destroy.notify = ftl_destroy;
	wl_signal_add(&view->ftl->events.destroy, &view->ftl_destroy);
	struct flwm_output *o = output_for_view(view);
	if (o) wlr_foreign_toplevel_handle_v1_output_enter(view->ftl, o->wlr_output);
}

void ftl_update_output(struct flwm_view *view) {
	if (!view->ftl) return;
	struct flwm_output *cur = output_for_view(view), *o;
	wl_list_for_each(o, &view->server->outputs, link) {
		if (o == cur) wlr_foreign_toplevel_handle_v1_output_enter(view->ftl, o->wlr_output);
		else wlr_foreign_toplevel_handle_v1_output_leave(view->ftl, o->wlr_output);
	}
}

/* ---- KDE server-decoration ---------------------------------------------- *
 * GTK 3 and 4 don't speak xdg-decoration but this one: told that the server
 * decorates by default, a window without its own header bar asks for SERVER
 * mode and draws no title bar itself, so we must draw one. */

struct flwm_kde_decoration {
	struct wlr_server_decoration *deco;
	struct flwm_server *server;
	struct wl_listener mode, destroy;
	struct wl_list link;
};

static struct flwm_kde_decoration *kde_decoration_for(struct flwm_server *server,
		struct wlr_surface *surface) {
	struct flwm_kde_decoration *k;
	wl_list_for_each(k, &server->kde_decorations, link)
		if (k->deco->surface == surface) return k;
	return NULL;
}

static struct flwm_view *view_from_surface(struct flwm_server *server, struct wlr_surface *surface) {
	struct flwm_view *v;
	wl_list_for_each(v, &server->views, link)
		if (v->xdg_toplevel && v->xdg_toplevel->base->surface == surface) return v;
	return NULL;
}

/* ssd from the KDE protocol, unless xdg-decoration already decided */
void kde_decoration_apply(struct flwm_server *server, struct wlr_surface *surface) {
	struct flwm_view *view = view_from_surface(server, surface);
	if (!view || view->decoration) return;
	struct flwm_kde_decoration *k = kde_decoration_for(server, surface);
	bool ssd = k && k->deco->mode == WLR_SERVER_DECORATION_MANAGER_MODE_SERVER;
	if (ssd == view->ssd) return;
	view->ssd = ssd;
	wlr_log(WLR_DEBUG, "%s: %s decorations (server-decoration)", view_title_or(view, "?"),
		ssd ? "server" : "client");
	if (view->mapped) decor_update(view);
}

static void kde_decoration_mode(struct wl_listener *listener, void *data) {
	struct flwm_kde_decoration *k = wl_container_of(listener, k, mode);
	kde_decoration_apply(k->server, k->deco->surface);
}

static void kde_decoration_destroy(struct wl_listener *listener, void *data) {
	struct flwm_kde_decoration *k = wl_container_of(listener, k, destroy);
	struct flwm_server *server = k->server;
	struct wlr_surface *surface = k->deco->surface;
	wl_list_remove(&k->mode.link);
	wl_list_remove(&k->destroy.link);
	wl_list_remove(&k->link);
	free(k);
	kde_decoration_apply(server, surface);
}

void server_new_kde_decoration(struct wl_listener *listener, void *data) {
	struct flwm_server *server = wl_container_of(listener, server, new_kde_decoration);
	struct flwm_kde_decoration *k = calloc(1, sizeof *k);
	if (!k) return;
	k->deco = data;
	k->server = server;
	k->mode.notify = kde_decoration_mode;
	wl_signal_add(&k->deco->events.mode, &k->mode);
	k->destroy.notify = kde_decoration_destroy;
	wl_signal_add(&k->deco->events.destroy, &k->destroy);
	wl_list_insert(&server->kde_decorations, &k->link);
	kde_decoration_apply(server, k->deco->surface);
}

void kde_deco_mgr_destroyed(struct wl_listener *listener, void *data) {
	struct flwm_server *server = wl_container_of(listener, server, kde_deco_mgr_destroy);
	wl_list_remove(&server->new_kde_decoration.link);
	wl_list_remove(&server->kde_deco_mgr_destroy.link);
}

/* ---- xdg-decoration ------------------------------------------------------ */

static void decoration_request_mode(struct wl_listener *listener, void *data) {
	struct flwm_view *view = wl_container_of(listener, view, decoration_request_mode);
	if (view->xdg_toplevel->base->initialized)
		wlr_xdg_toplevel_decoration_v1_set_mode(view->decoration,
			WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
	view->ssd = true;
}

static void decoration_destroy(struct wl_listener *listener, void *data) {
	struct flwm_view *view = wl_container_of(listener, view, decoration_destroy);
	wl_list_remove(&view->decoration_request_mode.link);
	wl_list_remove(&view->decoration_destroy.link);
	view->decoration = NULL;
	view->ssd = false;
	if (view->mapped) decor_update(view);
}

void server_new_toplevel_decoration(struct wl_listener *listener, void *data) {
	struct flwm_server *server = wl_container_of(listener, server, new_toplevel_decoration);
	struct wlr_xdg_toplevel_decoration_v1 *deco = data;
	struct flwm_view *view = view_from_toplevel(server, deco->toplevel);
	if (!view) return;
	view->decoration = deco;
	view->decoration_request_mode.notify = decoration_request_mode;
	wl_signal_add(&deco->events.request_mode, &view->decoration_request_mode);
	view->decoration_destroy.notify = decoration_destroy;
	wl_signal_add(&deco->events.destroy, &view->decoration_destroy);
	view->ssd = true;
	if (deco->toplevel->base->initialized)
		wlr_xdg_toplevel_decoration_v1_set_mode(deco, WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
}

/* ---- xdg-activation ------------------------------------------------------ */

void xdg_activation_request(struct wl_listener *listener, void *data) {
	struct flwm_server *server = wl_container_of(listener, server, request_activate);
	struct wlr_xdg_activation_v1_request_activate_event *ev = data;
	struct wlr_xdg_toplevel *t = wlr_xdg_toplevel_try_from_wlr_surface(ev->surface);
	if (!t) return;
	struct flwm_view *view = view_from_toplevel(server, t);
	wlr_log(WLR_DEBUG, "xdg-activation request for %s", view ? view_title_or(view, "?") : "?");
	if (view && view->mapped) view_focus(view);
}

#if FLWM_WLR_AT_LEAST(0, 19)
/* xdg-toplevel-icon-v1: a window names its icon (the Alt+Tab switcher shows
 * it). Icons sent as pixels are not used. */
void set_toplevel_icon(struct wl_listener *listener, void *data) {
	struct flwm_server *server = wl_container_of(listener, server, set_toplevel_icon);
	struct wlr_xdg_toplevel_icon_manager_v1_set_icon_event *ev = data;
	struct flwm_view *view = view_from_toplevel(server, ev->toplevel);
	if (!view) return;
	free(view->icon_name);
	view->icon_name = ev->icon && ev->icon->name && *ev->icon->name ? strdup(ev->icon->name) : NULL;
	wlr_log(WLR_DEBUG, "icon of %s: %s", view_title_or(view, "?"), view->icon_name ? view->icon_name : "(none)");
}
#endif


/* ---- fld_window_manager_v1: moves started from a client's own widgets --- */

static void fldwin_destroy(struct wl_client *client, struct wl_resource *resource) {
	wl_resource_destroy(resource);
}

static void fldwin_move(struct wl_client *client, struct wl_resource *resource,
		struct wl_resource *surface_resource) {
	struct flwm_server *server = wl_resource_get_user_data(resource);
	struct wlr_surface *surface = wlr_surface_from_resource(surface_resource);
	struct flwm_view *view = view_from_surface(server, surface);
	if (!view || !view->mapped || view->role != FLWM_ROLE_NORMAL) return;
	/* only while the button that started it is held, as with xdg_toplevel.move */
	if (server->seat->pointer_state.button_count == 0 || server->cursor_mode != FLWM_CURSOR_PASSTHROUGH)
		return;
	view_begin_interactive(view, FLWM_CURSOR_MOVE, 0);
}

/* ---- fld_pointer_tracker_v1: the pointer anywhere, relative to a surface --- */

struct flwm_pointer_tracker {
	struct wl_list link; /* flwm_server.pointer_trackers */
	struct wl_resource *resource;
	struct wlr_surface *surface;
	struct wl_listener surface_destroy;
	bool allowed; /* one of fldesktop's own programs */
	int last_x, last_y;
};

static bool find_surface_node(struct wlr_scene_node *node, struct wlr_surface *surface, int *x, int *y) {
	if (!node->enabled) return false;
	if (node->type == WLR_SCENE_NODE_BUFFER) {
		struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(wlr_scene_buffer_from_node(node));
		return ss && ss->surface == surface && wlr_scene_node_coords(node, x, y);
	}
	if (node->type != WLR_SCENE_NODE_TREE) return false;
	struct wlr_scene_tree *tree = wlr_scene_tree_from_node(node);
	struct wlr_scene_node *child;
	wl_list_for_each(child, &tree->children, link)
		if (find_surface_node(child, surface, x, y)) return true;
	return false;
}

static void tracker_send(struct flwm_server *server, struct flwm_pointer_tracker *t, bool force) {
	if (!t->allowed || !t->surface || !t->surface->mapped) return;
	int sx, sy;
	if (!find_surface_node(&server->scene->tree.node, t->surface, &sx, &sy)) return; /* hidden */
	double x = server->cursor->x - sx, y = server->cursor->y - sy;
	if (!force && (int)x == t->last_x && (int)y == t->last_y) return;
	t->last_x = (int)x;
	t->last_y = (int)y;
	fld_pointer_tracker_v1_send_motion(t->resource, wl_fixed_from_double(x), wl_fixed_from_double(y));
}

void view_pointer_moved(struct flwm_server *server) {
	struct flwm_pointer_tracker *t;
	wl_list_for_each(t, &server->pointer_trackers, link) tracker_send(server, t, false);
}

static void tracker_surface_destroy(struct wl_listener *l, void *data) {
	struct flwm_pointer_tracker *t = wl_container_of(l, t, surface_destroy);
	t->surface = NULL;
	wl_list_remove(&t->surface_destroy.link);
	wl_list_init(&t->surface_destroy.link);
}

static void tracker_resource_destroy(struct wl_resource *resource) {
	struct flwm_pointer_tracker *t = wl_resource_get_user_data(resource);
	if (!t) return;
	wl_list_remove(&t->link);
	wl_list_remove(&t->surface_destroy.link);
	free(t);
}

static void tracker_destroy(struct wl_client *client, struct wl_resource *resource) {
	wl_resource_destroy(resource);
}

static const struct fld_pointer_tracker_v1_interface tracker_impl = {
	.destroy = tracker_destroy,
};

static void fldwin_track_pointer(struct wl_client *client, struct wl_resource *resource, uint32_t id,
		struct wl_resource *surface_resource) {
	struct flwm_server *server = wl_resource_get_user_data(resource);
	struct flwm_pointer_tracker *t = calloc(1, sizeof(*t));
	if (!t) {
		wl_client_post_no_memory(client);
		return;
	}
	t->resource = wl_resource_create(client, &fld_pointer_tracker_v1_interface,
		wl_resource_get_version(resource), id);
	if (!t->resource) {
		free(t);
		wl_client_post_no_memory(client);
		return;
	}
	wl_resource_set_implementation(t->resource, &tracker_impl, t, tracker_resource_destroy);
	t->surface = wlr_surface_from_resource(surface_resource);
	t->surface_destroy.notify = tracker_surface_destroy;
	wl_signal_add(&t->surface->events.destroy, &t->surface_destroy);
	/* the pointer position anywhere is no business of other programs */
	t->allowed = !protocols_client_sandboxed(client) && flwm_client_exe_is(server, client, NULL);
	if (!t->allowed) wlr_log(WLR_INFO, "pointer tracking refused to a foreign program");
	wl_list_insert(&server->pointer_trackers, &t->link);
	tracker_send(server, t, true);
}

static const struct fld_window_manager_v1_interface fldwin_impl = {
	.destroy = fldwin_destroy,
	.move = fldwin_move,
	.track_pointer = fldwin_track_pointer,
};

void fldwin_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
	struct wl_resource *r = wl_resource_create(client, &fld_window_manager_v1_interface, version, id);
	if (!r) {
		wl_client_post_no_memory(client);
		return;
	}
	wl_resource_set_implementation(r, &fldwin_impl, data, NULL);
}
