/* fl-wm views: maximize, snap, minimize, fullscreen, close, show desktop */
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

/* ---- window states ------------------------------------------------------- */

static void usable_area_for(struct flwm_view *view, struct wlr_box *ua) {
	struct flwm_output *o = output_for_view(view);
	if (o) *ua = o->usable_area;
	else *ua = (struct wlr_box){0, 0, 1280, 720};
}

void apply_box(struct flwm_view *view, struct wlr_box *box) {
	/* box is the outer frame (decorations included) */
	int T = deco_top(view), B = deco_side(view);
	int w = box->width - 2 * B, h = box->height - T - B;
	if (w < 1) w = 1;
	if (h < 1) h = 1;
	view_configure_size(view, w, h);
	view_set_position(view, box->x + B, box->y + T);
}

static void save_geometry(struct flwm_view *view) {
	struct wlr_box geo;
	view_get_geometry(view, &geo);
	view->saved = geo;
}

static void restore_geometry(struct flwm_view *view) {
	if (view->saved.width <= 0) return;
	view_configure_size(view, view->saved.width, view->saved.height);
	view_set_position(view, view->saved.x, view->saved.y);
}

void view_set_maximized(struct flwm_view *view, bool maximized) {
	if (view->role != FLWM_ROLE_NORMAL || !view_initialized(view)) return;
	if (view->fullscreen) view_set_fullscreen(view, false);
	if (view->maximized == maximized) {
		view_reconfigure(view);
		return;
	}
	if (maximized) {
		/* a snapped window keeps the geometry it had before the snap */
		if (view->snap != FLWM_SNAP_NONE) view->snap = FLWM_SNAP_NONE;
		else save_geometry(view);
		view->maximized = true;
		struct wlr_box ua;
		usable_area_for(view, &ua);
		apply_box(view, &ua);
	} else {
		view->maximized = false;
		restore_geometry(view);
	}
	view_send_maximized(view, maximized);
	if (view->ftl) wlr_foreign_toplevel_handle_v1_set_maximized(view->ftl, maximized);
	view->decor.width = -1; /* force re-render (rounded corners, handles) */
	decor_update(view);
}

void view_resize_to(struct flwm_view *view, int w, int h) {
	view->snap = FLWM_SNAP_NONE;
	view_configure_size(view, w < 64 ? 64 : w, h < 64 ? 64 : h);
}

void view_set_geometry(struct flwm_view *view, const struct wlr_box *g) {
	view_configure_size(view, g->width, g->height);
	view_set_position(view, g->x, g->y);
}

enum flwm_snap view_snap_state(struct flwm_view *view) {
	return view->maximized ? FLWM_SNAP_MAXIMIZED : view->snap;
}

static void apply_snap(struct flwm_view *view) {
	struct wlr_box ua;
	usable_area_for(view, &ua);
	struct flwm_rect r = flwm_snap_rect(view->snap, (struct flwm_rect){ua.x, ua.y, ua.width, ua.height});
	struct wlr_box box = {r.x, r.y, r.width, r.height};
	apply_box(view, &box);
}

void view_set_snap(struct flwm_view *view, enum flwm_snap snap) {
	if (view->role != FLWM_ROLE_NORMAL || !view_initialized(view)) return;
	if (snap == FLWM_SNAP_MINIMIZED) {
		view_set_minimized(view, true);
		return;
	}
	if (snap == FLWM_SNAP_MAXIMIZED) {
		view_set_maximized(view, true);
		return;
	}
	if (view->fullscreen) view_set_fullscreen(view, false);
	if (snap == FLWM_SNAP_NONE) {
		if (view->maximized) {
			view_set_maximized(view, false);
		} else if (view->snap != FLWM_SNAP_NONE) {
			view->snap = FLWM_SNAP_NONE;
			restore_geometry(view);
		}
		return;
	}
	if (view->maximized) {
		/* keep the geometry saved by maximizing */
		view->maximized = false;
		view_send_maximized(view, false);
		if (view->ftl) wlr_foreign_toplevel_handle_v1_set_maximized(view->ftl, false);
		view->decor.width = -1;
	} else if (view->snap == FLWM_SNAP_NONE) {
		save_geometry(view);
	}
	view->snap = snap;
	apply_snap(view);
	decor_update(view);
}

void view_set_minimized(struct flwm_view *view, bool minimized) {
	if (view->role != FLWM_ROLE_NORMAL || view->minimized == minimized) return;
	view->minimized = minimized;
	wlr_scene_node_set_enabled(&view->tree->node, !minimized && view_on_current(view));
	if (is_x11(view)) xwayland_view_set_minimized(view, minimized);
	if (view->ftl) wlr_foreign_toplevel_handle_v1_set_minimized(view->ftl, minimized);
	if (minimized) {
		struct flwm_server *server = view->server;
		if (server->panel_kept_active == view) {
			/* minimized from the taskbar while the panel has the keyboard */
			release_panel_kept(server);
			wl_list_remove(&view->link);
			wl_list_insert(server->views.prev, &view->link);
			view_focus_next_available(server);
		} else if (view_focused(server) == view) {
			view_set_activated(view, false);
			if (view->ftl) wlr_foreign_toplevel_handle_v1_set_activated(view->ftl, false);
			wlr_seat_keyboard_notify_clear_focus(view->server->seat);
			/* move to the end of the focus list so it is not picked again */
			wl_list_remove(&view->link);
			wl_list_insert(view->server->views.prev, &view->link);
			view_focus_next_available(view->server);
		}
	} else {
		view->hidden_by_show_desktop = false;
	}
}

void view_set_fullscreen(struct flwm_view *view, bool fullscreen) {
	if (view->role != FLWM_ROLE_NORMAL || !view_initialized(view)) return;
	if (view->fullscreen == fullscreen) {
		view_reconfigure(view);
		return;
	}
	struct flwm_server *server = view->server;
	if (fullscreen) {
		if (!view->maximized) save_geometry(view);
		struct flwm_output *o = output_for_view(view);
		view->fullscreen = true;
		wlr_scene_node_reparent(&view->tree->node, server->layer_top);
		if (o) {
			view_configure_size(view, o->full_area.width, o->full_area.height);
			view_set_position(view, o->full_area.x, o->full_area.y);
		}
	} else {
		view->fullscreen = false;
		wlr_scene_node_reparent(&view->tree->node, view->above ? server->layer_above : server->layer_views);
		if (view->maximized) {
			struct wlr_box ua;
			usable_area_for(view, &ua);
			apply_box(view, &ua);
		} else {
			restore_geometry(view);
		}
	}
	view_send_fullscreen(view, fullscreen);
	if (view->ftl) wlr_foreign_toplevel_handle_v1_set_fullscreen(view->ftl, fullscreen);
	decor_update(view);
}

bool view_has_menus(struct flwm_view *view) {
	return view && !is_x11(view) && view->xdg_toplevel && !wl_list_empty(&view->xdg_toplevel->base->popups);
}

void view_dismiss_menus(struct flwm_view *view) {
	if (!view_has_menus(view)) return;
	struct wlr_seat *seat = view->server->seat;
	/* FLTK (and others) take no popup grab: destroying the popup only makes
	 * them map it again. Escape, sent where the client expects keys, ends
	 * the menu loop the way the user would. */
	if (seat->keyboard_state.focused_surface != view->xdg_toplevel->base->surface) return;
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	uint32_t ms = (uint32_t)(now.tv_sec * 1000 + now.tv_nsec / 1000000);
	wlr_seat_keyboard_notify_key(seat, ms, KEY_ESC, WL_KEYBOARD_KEY_STATE_PRESSED);
	wlr_seat_keyboard_notify_key(seat, ms, KEY_ESC, WL_KEYBOARD_KEY_STATE_RELEASED);
}

/* a close that waits for the client's menus to go (at most about a second) */
static int close_retry(void *data) {
	struct flwm_view *view = data;
	if (view_has_menus(view) && ++view->close_tries < 10) {
		wl_event_source_timer_update(view->close_timer, 100);
		return 0;
	}
	wl_event_source_remove(view->close_timer);
	view->close_timer = NULL;
	wlr_xdg_toplevel_send_close(view->xdg_toplevel);
	return 0;
}

void view_close(struct flwm_view *view) {
	if (is_x11(view)) {
		xwayland_view_close(view);
		return;
	}
	if (view_has_menus(view)) {
		/* a client inside a menu loop ignores the request: end the menu first */
		view_dismiss_menus(view);
		if (!view->close_timer) {
			view->close_tries = 0;
			view->close_timer = wl_event_loop_add_timer(view->server->event_loop, close_retry, view);
		}
		if (view->close_timer) {
			wl_event_source_timer_update(view->close_timer, 50);
			return;
		}
	}
	wlr_xdg_toplevel_send_close(view->xdg_toplevel);
}

void views_reconfigure_maximized(struct flwm_server *server) {
	struct flwm_view *view;
	wl_list_for_each(view, &server->views, link) {
		if (!view->mapped || view->role != FLWM_ROLE_NORMAL) continue;
		if (view->fullscreen) {
			struct flwm_output *o = output_for_view(view);
			if (!o) continue;
			view_configure_size(view, o->full_area.width, o->full_area.height);
			view_set_position(view, o->full_area.x, o->full_area.y);
		} else if (view->maximized) {
			struct wlr_box ua;
			usable_area_for(view, &ua);
			apply_box(view, &ua);
		} else if (view->snap != FLWM_SNAP_NONE) {
			apply_snap(view);
		}
	}
}

/* Super+D: the first press minimizes every window of the workspace and
 * remembers them; the next one brings back exactly those, in their stacking
 * order. The views are collected first: minimizing the focused one moves it
 * in server->views (the focus order), which would end a loop over the list. */
void views_show_desktop(struct flwm_server *server) {
	struct flwm_view *view;
	int n = 0;
	wl_list_for_each(view, &server->views, link) n++;
	if (n == 0) return;
	struct flwm_view **list = calloc((size_t)n, sizeof *list);
	if (!list) return;
	int nvis = 0, nhid = 0;
	wl_list_for_each(view, &server->views, link)
		if (view->mapped && view->role == FLWM_ROLE_NORMAL && view_on_current(view) && !view->minimized) nvis++;
	if (nvis > 0) {
		/* server->views is most recent first: keep that order */
		wl_list_for_each(view, &server->views, link)
			if (view->mapped && view->role == FLWM_ROLE_NORMAL && view_on_current(view) && !view->minimized)
				list[nhid++] = view;
		wl_list_for_each(view, &server->views, link) view->hidden_by_show_desktop = false;
		for (int i = 0; i < nhid; i++) {
			view_set_minimized(list[i], true);
			list[i]->hidden_by_show_desktop = true;
			list[i]->show_desktop_order = i;
		}
	} else {
		wl_list_for_each(view, &server->views, link)
			if (view->mapped && view->hidden_by_show_desktop && view->minimized && view_on_current(view))
				list[nhid++] = view;
		/* back in the order they had: the bottom one first, so each raise
		 * puts the next one above it; the top one gets the focus */
		for (int i = 0; i < nhid; i++)
			for (int j = i + 1; j < nhid; j++)
				if (list[j]->show_desktop_order < list[i]->show_desktop_order) {
					struct flwm_view *t = list[i];
					list[i] = list[j];
					list[j] = t;
				}
		for (int i = nhid - 1; i >= 0; i--) {
			view_set_minimized(list[i], false);
			view_raise(list[i]);
		}
		if (nhid > 0) view_focus(list[0]);
		else view_focus_next_available(server);
	}
	free(list);
}
