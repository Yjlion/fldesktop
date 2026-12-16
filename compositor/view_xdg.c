/* fl-wm views: xdg toplevels (map, unmap, commit, requests) and popups */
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

/* ---- xdg toplevel events ------------------------------------------------- */

void view_handle_map(struct flwm_view *view, bool maximized, bool fullscreen, bool focus) {
	struct flwm_server *server = view->server;
	if (!is_x11(view)) view_detect_role(view);
	view->mapped = true;
	/* new windows open on the workspace the user is on */
	workspace_sync(server);
	if (!view->sticky) view->workspace = server->cur_workspace;
	wlr_log(WLR_DEBUG, "map: app_id=%s title=%s role=%d%s",
		view_app_id(view) ? view_app_id(view) : "(null)", view_title_or(view, "(null)"), view->role,
		is_x11(view) ? " (X11)" : "");
	wlr_scene_node_set_enabled(&view->tree->node, true);
	if (view->role != FLWM_ROLE_NORMAL) {
		/* FLTK's borderless windows only redraw after a second configure
		 * (Weston sends two). Shell windows that never get the focus (the
		 * on-screen keyboard, notifications) would otherwise get just the
		 * initial one and never show anything but their first frame. */
		wlr_xdg_surface_schedule_configure(view->xdg_toplevel->base);
		view_reposition_shell(view);
		if (view->role == FLWM_ROLE_PANEL || view->role == FLWM_ROLE_OSK) arrange_all(server);
		if (view->role == FLWM_ROLE_LAUNCHER || view->role == FLWM_ROLE_POPUP || view->role == FLWM_ROLE_SNIP)
			view_focus(view);
		if (view->role == FLWM_ROLE_DESKTOP && !view_focused(server)) view_focus(view);
		if (view->role == FLWM_ROLE_LOCK) {
			view_focus(view);
			lock_view_mapped(server, view);
		}
		return;
	}
	if (!view->placed) place_new_view(view);
	if (!view->serial) view->serial = ++server->map_serial;
	view_apply_rules(view, &maximized, &fullscreen, &focus);
	view_ftl_create(view);
	capture_view_map(view);
	decor_update(view);
	if (maximized) view_set_maximized(view, true);
	if (fullscreen) view_set_fullscreen(view, true);
	if (focus) view_focus(view);
	else view_raise(view);
	view_tile_arrange(server);
	anim_view_open(view);
}

static void view_map(struct wl_listener *listener, void *data) {
	struct flwm_view *view = wl_container_of(listener, view, map);
	view_handle_map(view, view->xdg_toplevel->requested.maximized,
		view->xdg_toplevel->requested.fullscreen, true);
}

void view_handle_unmap(struct flwm_view *view) {
	struct flwm_server *server = view->server;
	anim_view_stop(view);
	wlr_log(WLR_DEBUG, "unmap: %s", view_title_or(view, "?"));
	if (view == server->grabbed_view) input_reset_cursor_mode(server);
	if (server->cycle_current == view) server->cycle_current = NULL;
	if (server->resize_view == view) server->resize_view = NULL;
	switcher_view_gone(server, view);
	if (server->hover_view == view) server->hover_view = NULL;
	if (server->last_click_view == view) server->last_click_view = NULL;
	if (view->close_timer) {
		wl_event_source_remove(view->close_timer);
		view->close_timer = NULL;
	}
	bool was_focused = view_focused(server) == view;
	view->mapped = false;
	view_tile_arrange(server);
	/* the decorations are ours, not the surface's: hide them with it */
	wlr_scene_node_set_enabled(&view->tree->node, false);
	if (view->ftl) {
		wlr_foreign_toplevel_handle_v1_destroy(view->ftl);
		view->ftl = NULL;
	}
	capture_view_unmap(view);
	if (view->role == FLWM_ROLE_PANEL || view->role == FLWM_ROLE_OSK) arrange_all(server);
	if (was_focused) {
		wlr_seat_keyboard_notify_clear_focus(server->seat);
		wl_list_remove(&view->link);
		wl_list_insert(server->views.prev, &view->link);
		view_focus_next_available(server);
	}
}

static void view_unmap(struct wl_listener *listener, void *data) {
	struct flwm_view *view = wl_container_of(listener, view, unmap);
	view_handle_unmap(view);
}

static void view_commit(struct wl_listener *listener, void *data) {
	struct flwm_view *view = wl_container_of(listener, view, commit);
	struct wlr_xdg_surface *base = view->xdg_toplevel->base;
	if (base->initial_commit) {
		view_detect_role(view);
		if (view->decoration) {
			wlr_xdg_toplevel_decoration_v1_set_mode(view->decoration,
				WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
			view->ssd = true;
		} else {
			kde_decoration_apply(view->server, base->surface);
		}
		switch (view->role) {
		case FLWM_ROLE_PANEL:
		case FLWM_ROLE_DESKTOP:
			view->requested_w = view->requested_h = -1;
			view_reposition_shell(view);
			break;
		default: {
			wlr_xdg_toplevel_set_size(view->xdg_toplevel, 0, 0);
			struct flwm_output *o = output_at(view->server, view->server->cursor->x,
				view->server->cursor->y);
			if (o && wl_resource_get_version(view->xdg_toplevel->resource) >=
					XDG_TOPLEVEL_CONFIGURE_BOUNDS_SINCE_VERSION)
				wlr_xdg_toplevel_set_bounds(view->xdg_toplevel,
					o->usable_area.width - 2 * decor_border(view->server),
					o->usable_area.height - deco_top(view) - decor_border(view->server));
			break;
		}
		}
		return;
	}
	view_handle_commit(view);
}

void view_handle_commit(struct flwm_view *view) {
	update_surface_offset(view);
	if (!view->mapped) return;
	if (view->opacity > 0 && view->opacity < 1 && !anim_running(view)) view_apply_opacity(view);
	if (view->role != FLWM_ROLE_NORMAL) {
		struct wlr_box geo;
		content_geometry(view, &geo);
		if (view->role == FLWM_ROLE_PANEL || view->role == FLWM_ROLE_OSK) {
			/* size may have changed: re-arrange usable areas */
			if (geo.width != view->committed_w || geo.height != view->committed_h) {
				view->committed_w = geo.width;
				view->committed_h = geo.height;
				arrange_all(view->server);
			} else {
				view_reposition_shell(view);
			}
		} else {
			view_reposition_shell(view);
		}
		return;
	}
	/* while resizing from the top/left edge keep the opposite edge anchored */
	/* (X11 windows are configured with their new position right away) */
	struct flwm_server *server = view->server;
	if (server->cursor_mode == FLWM_CURSOR_RESIZE && server->grabbed_view == view && !is_x11(view)) {
		struct wlr_box geo;
		content_geometry(view, &geo);
		int x = view->x, y = view->y;
		if (server->resize_edges & WLR_EDGE_LEFT)
			x = server->grab_geobox.x + server->grab_geobox.width - geo.width;
		if (server->resize_edges & WLR_EDGE_TOP)
			y = server->grab_geobox.y + server->grab_geobox.height - geo.height;
		if (x != view->x || y != view->y) view_set_position(view, x, y);
	}
	decor_update(view);
	ftl_update_output(view);
}

static void view_destroy(struct wl_listener *listener, void *data) {
	struct flwm_view *view = wl_container_of(listener, view, destroy);
	wl_list_remove(&view->map.link);
	wl_list_remove(&view->unmap.link);
	wl_list_remove(&view->commit.link);
	if (view->decoration) {
		wl_list_remove(&view->decoration_request_mode.link);
		wl_list_remove(&view->decoration_destroy.link);
	}
	view_free(view);
}

void view_free(struct flwm_view *view) {
	struct flwm_server *server = view->server;
	/* a client that dies (or crashes) may not unmap first */
	if (view == server->grabbed_view) {
		server->grabbed_view = NULL; /* its toplevel is going: no configure */
		input_reset_cursor_mode(server);
	}
	if (server->cycle_current == view) server->cycle_current = NULL;
	switcher_view_gone(server, view);
	if (server->hover_view == view) server->hover_view = NULL;
	if (server->last_click_view == view) server->last_click_view = NULL;
	if (server->panel_kept_active == view) server->panel_kept_active = NULL;
	if (view->ftl) wlr_foreign_toplevel_handle_v1_destroy(view->ftl);
	capture_view_unmap(view);
	wl_list_remove(&view->destroy.link);
	wl_list_remove(&view->request_move.link);
	wl_list_remove(&view->request_resize.link);
	wl_list_remove(&view->request_maximize.link);
	wl_list_remove(&view->request_minimize.link);
	wl_list_remove(&view->request_fullscreen.link);
	wl_list_remove(&view->set_title.link);
	wl_list_remove(&view->set_app_id.link);
	wl_list_remove(&view->set_parent.link);
	wl_list_remove(&view->link);
	/* wlroots destroys the surface's scene nodes, but view->tree and the
	 * decorations in it are ours; their node data points at this view */
	view_round_finish(view);
	wlr_scene_node_destroy(&view->tree->node);
	view->decor.tree = NULL;
	free(view->decor.title_text);
	free(view->icon_name);
	free(view);
}

static void view_request_move(struct wl_listener *listener, void *data) {
	struct flwm_view *view = wl_container_of(listener, view, request_move);
	if (view->role == FLWM_ROLE_NORMAL) view_begin_interactive(view, FLWM_CURSOR_MOVE, 0);
}

static void view_request_resize(struct wl_listener *listener, void *data) {
	struct wlr_xdg_toplevel_resize_event *event = data;
	struct flwm_view *view = wl_container_of(listener, view, request_resize);
	if (view->role == FLWM_ROLE_NORMAL)
		view_begin_interactive(view, FLWM_CURSOR_RESIZE, event->edges);
}

static void view_request_maximize(struct wl_listener *listener, void *data) {
	struct flwm_view *view = wl_container_of(listener, view, request_maximize);
	if (!view->mapped) {
		if (view->xdg_toplevel->base->initialized)
			wlr_xdg_surface_schedule_configure(view->xdg_toplevel->base);
		return; /* handled on map */
	}
	view_set_maximized(view, view->xdg_toplevel->requested.maximized);
}

static void view_request_minimize(struct wl_listener *listener, void *data) {
	struct flwm_view *view = wl_container_of(listener, view, request_minimize);
	if (view->mapped) view_set_minimized(view, true);
}

static void view_request_fullscreen(struct wl_listener *listener, void *data) {
	struct flwm_view *view = wl_container_of(listener, view, request_fullscreen);
	if (!view->mapped) {
		if (view->xdg_toplevel->base->initialized)
			wlr_xdg_surface_schedule_configure(view->xdg_toplevel->base);
		return;
	}
	view_set_fullscreen(view, view->xdg_toplevel->requested.fullscreen);
}

static void view_set_title(struct wl_listener *listener, void *data) {
	struct flwm_view *view = wl_container_of(listener, view, set_title);
	if (view->ftl && view_title(view))
		wlr_foreign_toplevel_handle_v1_set_title(view->ftl, view_title(view));
	capture_view_update(view);
	if (view->mapped) decor_update(view);
}

/* a window that becomes a dialog leaves the panel's list, and comes back
 * when it has no parent any more */
static void view_set_parent(struct wl_listener *listener, void *data) {
	struct flwm_view *view = wl_container_of(listener, view, set_parent);
	if (view_parent(view)) view_ftl_destroy(view);
	else view_ftl_create(view);
}

static void view_set_app_id(struct wl_listener *listener, void *data) {
	struct flwm_view *view = wl_container_of(listener, view, set_app_id);
	if (view->ftl && view_app_id(view))
		wlr_foreign_toplevel_handle_v1_set_app_id(view->ftl, view_app_id(view));
	capture_view_update(view);
}

struct flwm_view *view_new(struct flwm_server *server, enum flwm_view_type type) {
	struct flwm_view *view = calloc(1, sizeof(*view));
	view->server = server;
	view->type = type;
	view->tree = wlr_scene_tree_create(server->layer_views);
	view->desc.kind = FLWM_NODE_VIEW;
	view->desc.ptr = view;
	view->tree->node.data = &view->desc;
	wlr_scene_node_set_enabled(&view->tree->node, false);
	wl_list_insert(server->views.prev, &view->link);
	return view;
}

void server_new_xdg_toplevel(struct wl_listener *listener, void *data) {
	struct flwm_server *server = wl_container_of(listener, server, new_xdg_toplevel);
	struct wlr_xdg_toplevel *xdg_toplevel = data;

	struct flwm_view *view = view_new(server, FLWM_VIEW_XDG);
	view->xdg_toplevel = xdg_toplevel;
	view->surface_tree = wlr_scene_xdg_surface_create(view->tree, xdg_toplevel->base);
	xdg_toplevel->base->data = view->surface_tree;

	view->map.notify = view_map;
	wl_signal_add(&xdg_toplevel->base->surface->events.map, &view->map);
	view->unmap.notify = view_unmap;
	wl_signal_add(&xdg_toplevel->base->surface->events.unmap, &view->unmap);
	view->commit.notify = view_commit;
	wl_signal_add(&xdg_toplevel->base->surface->events.commit, &view->commit);
	view->destroy.notify = view_destroy;
	wl_signal_add(&xdg_toplevel->events.destroy, &view->destroy);
	view->request_move.notify = view_request_move;
	wl_signal_add(&xdg_toplevel->events.request_move, &view->request_move);
	view->request_resize.notify = view_request_resize;
	wl_signal_add(&xdg_toplevel->events.request_resize, &view->request_resize);
	view->request_maximize.notify = view_request_maximize;
	wl_signal_add(&xdg_toplevel->events.request_maximize, &view->request_maximize);
	view->request_minimize.notify = view_request_minimize;
	wl_signal_add(&xdg_toplevel->events.request_minimize, &view->request_minimize);
	view->request_fullscreen.notify = view_request_fullscreen;
	wl_signal_add(&xdg_toplevel->events.request_fullscreen, &view->request_fullscreen);
	view->set_title.notify = view_set_title;
	wl_signal_add(&xdg_toplevel->events.set_title, &view->set_title);
	view->set_app_id.notify = view_set_app_id;
	wl_signal_add(&xdg_toplevel->events.set_app_id, &view->set_app_id);
	view->set_parent.notify = view_set_parent;
	wl_signal_add(&xdg_toplevel->events.set_parent, &view->set_parent);
}

/* ---- popups ------------------------------------------------------------- */

static void popup_unconstrain(struct flwm_popup *popup) {
	struct wlr_xdg_popup *xdg_popup = popup->xdg_popup;
	/* find the toplevel at the root of the popup chain */
	struct wlr_surface *parent = xdg_popup->parent;
	struct wlr_xdg_toplevel *top = NULL;
	struct wlr_layer_surface_v1 *layer = NULL;
	while (parent) {
		struct wlr_xdg_popup *pp = wlr_xdg_popup_try_from_wlr_surface(parent);
		if (!pp) {
			top = wlr_xdg_toplevel_try_from_wlr_surface(parent);
			if (!top) layer = wlr_layer_surface_v1_try_from_wlr_surface(parent);
			break;
		}
		parent = pp->parent;
	}
	if (layer) { /* a menu of fl-panel, fl-desktop or another layer surface: its output */
		struct flwm_layer_surface *ls = layer->data;
		struct wlr_box lb;
		if (!ls || !ls->output || !layer_box(ls, &lb)) return;
		struct wlr_box box = ls->output->full_area;
		box.x -= lb.x;
		box.y -= lb.y;
		wlr_xdg_popup_unconstrain_from_box(xdg_popup, &box);
		return;
	}
	if (!top || !top->base->data) return;
	struct wlr_scene_tree *tree = top->base->data; /* the toplevel's surface tree */
	struct wlr_scene_node *n = &tree->node;
	while (n && !(n->data && ((struct flwm_node_desc *)n->data)->kind == FLWM_NODE_VIEW))
		n = n->parent ? &n->parent->node : NULL;
	if (!n) return;
	struct flwm_view *view = ((struct flwm_node_desc *)n->data)->ptr;
	int lx, ly; /* toplevel surface origin in layout coordinates */
	wlr_scene_node_coords(&tree->node, &lx, &ly);
	struct wlr_box geo;
	view_get_geometry(view, &geo);
	struct flwm_output *o = output_at(view->server, geo.x + geo.width / 2.0, geo.y + geo.height / 2.0);
	if (!o) return;
	struct wlr_box box = o->full_area;
	box.x -= lx;
	box.y -= ly;
	wlr_xdg_popup_unconstrain_from_box(xdg_popup, &box);
}

static void popup_commit(struct wl_listener *listener, void *data) {
	struct flwm_popup *popup = wl_container_of(listener, popup, commit);
	if (popup->xdg_popup->base->initial_commit) {
		popup_unconstrain(popup);
		wlr_xdg_surface_schedule_configure(popup->xdg_popup->base);
	}
}

static void popup_destroy(struct wl_listener *listener, void *data) {
	struct flwm_popup *popup = wl_container_of(listener, popup, destroy);
	wl_list_remove(&popup->commit.link);
	wl_list_remove(&popup->destroy.link);
	free(popup);
}

void view_popup_create(struct wlr_xdg_popup *xdg_popup, struct wlr_scene_tree *parent_tree) {
	struct flwm_popup *popup = calloc(1, sizeof(*popup));
	popup->xdg_popup = xdg_popup;
	xdg_popup->base->data = wlr_scene_xdg_surface_create(parent_tree, xdg_popup->base);

	popup->commit.notify = popup_commit;
	wl_signal_add(&xdg_popup->base->surface->events.commit, &popup->commit);
	popup->destroy.notify = popup_destroy;
	wl_signal_add(&xdg_popup->events.destroy, &popup->destroy);
}

void server_new_xdg_popup(struct wl_listener *listener, void *data) {
	struct wlr_xdg_popup *xdg_popup = data;
	/* popups of layer surfaces get their parent later; layer.c handles them */
	if (!xdg_popup->parent) return;
	struct wlr_xdg_surface *parent = wlr_xdg_surface_try_from_wlr_surface(xdg_popup->parent);
	if (!parent || !parent->data) return;
	view_popup_create(xdg_popup, parent->data);
}
