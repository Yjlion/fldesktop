/* fl-wm views: where the shell's windows and new normal windows go */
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

/* ---- shell role placement ------------------------------------------------ */

static void request_size(struct flwm_view *view, int w, int h) {
	if (view->requested_w == w && view->requested_h == h) return;
	view->requested_w = w;
	view->requested_h = h;
	if (view->xdg_toplevel->base->initialized) wlr_xdg_toplevel_set_size(view->xdg_toplevel, w, h);
}

void view_reposition_shell(struct flwm_view *view) {
	struct flwm_server *server = view->server;
	struct wlr_box geo;
	flwm_xdg_geometry(view->xdg_toplevel->base, &geo);
	struct flwm_output *o;
	switch (view->role) {
	case FLWM_ROLE_PANEL:
		o = output_primary(server);
		if (!o) return;
		/* never send a 0 height: FLTK treats it as a zero sized window and
		 * stops drawing. Before the first buffer let the client choose. */
		if (geo.height > 0) request_size(view, o->full_area.width, geo.height);
		else request_size(view, 0, 0);
		view_set_position(view, o->full_area.x,
			server->config.panel_top ? o->full_area.y
				: o->full_area.y + o->full_area.height - geo.height);
		break;
	case FLWM_ROLE_DESKTOP:
		o = output_primary(server);
		if (!o) return;
		request_size(view, o->full_area.width, o->full_area.height);
		view_set_position(view, o->full_area.x, o->full_area.y);
		break;
	case FLWM_ROLE_LAUNCHER: {
		o = output_at(server, server->cursor->x, server->cursor->y);
		if (!o) return;
		struct wlr_box ua = o->usable_area;
		int y = server->config.panel_top ? ua.y + 4 : ua.y + ua.height - geo.height - 4;
		view_set_position(view, ua.x + 4, y);
		break;
	}
	case FLWM_ROLE_OSD:
		o = output_primary(server);
		if (!o) return;
		view_set_position(view, o->usable_area.x + (o->usable_area.width - geo.width) / 2,
			o->usable_area.y + o->usable_area.height - geo.height - 48);
		break;
	case FLWM_ROLE_POPUP: {
		/* next to the panel, centred on the button that opened it (its x
		 * range comes in the title), else on the pointer: a popup opened
		 * from the keyboard or a screen reader goes to its button too */
		int center = (int)server->cursor->x;
		o = NULL;
		if (view->popup_x1 >= 0) {
			struct flwm_view *panel = NULL, *v;
			wl_list_for_each(v, &server->views, link) {
				if (v->role != FLWM_ROLE_PANEL || !v->mapped || !view_same_client(v, view)) continue;
				if (!panel) panel = v;
				struct wlr_box pg;
				view_get_geometry(v, &pg);
				if (server->cursor->x >= pg.x && server->cursor->x < pg.x + pg.width) panel = v;
			}
			struct flwm_layer_surface *pl = layer_find_shell(server, FLWM_ROLE_PANEL);
			struct wlr_box pb;
			if (panel) {
				center = panel->x + (view->popup_x1 + view->popup_x2) / 2;
				o = output_at(server, center, panel->y);
			} else if (pl && view->xdg_toplevel &&
					wl_resource_get_client(pl->layer_surface->resource) ==
						wl_resource_get_client(view->xdg_toplevel->resource) &&
					layer_box(pl, &pb)) {
				center = pb.x + (view->popup_x1 + view->popup_x2) / 2;
				o = output_at(server, center, pb.y);
			}
		}
		if (!o) o = output_at(server, server->cursor->x, server->cursor->y);
		if (!o) return;
		struct wlr_box ua = o->usable_area;
		int x = flwm_popup_x(center, geo.width, ua.x, ua.width);
		int y = server->config.panel_top ? ua.y + 4 : ua.y + ua.height - geo.height - 4;
		if (!view->placed) {
			view_set_position(view, x, y);
			view->placed = true;
		} else {
			view_set_position(view, view->x, y);
		}
		break;
	}
	case FLWM_ROLE_LOCK:
		/* the whole primary output (the others show the cover) */
		o = output_primary(server);
		if (!o) return;
		request_size(view, o->full_area.width, o->full_area.height);
		view_set_position(view, o->full_area.x, o->full_area.y);
		break;
	case FLWM_ROLE_SNIP: {
		/* the whole output layout, over the panel */
		struct wlr_box box;
		wlr_output_layout_get_box(server->output_layout, NULL, &box);
		if (box.width <= 0 || box.height <= 0) return;
		request_size(view, box.width, box.height);
		view_set_position(view, box.x, box.y);
		break;
	}
	case FLWM_ROLE_NOTIFY:
		/* top right corner of the usable area (below a top panel) */
		o = output_primary(server);
		if (!o) return;
		view_set_position(view, o->usable_area.x + o->usable_area.width - geo.width - 8,
			o->usable_area.y + 8);
		break;
	case FLWM_ROLE_OSK: {
		/* docked at the bottom, above a bottom panel */
		o = output_primary(server);
		if (!o) return;
		int panel_h = 0;
		struct flwm_view *panel = view_find_role(server, FLWM_ROLE_PANEL);
		struct flwm_layer_surface *pl = layer_find_shell(server, FLWM_ROLE_PANEL);
		struct wlr_box pg;
		if (panel && !server->config.panel_top) {
			flwm_xdg_geometry(panel->xdg_toplevel->base, &pg);
			panel_h = pg.height;
		} else if (pl && pl->output == o && layer_box(pl, &pg) &&
				pg.y + pg.height >= o->full_area.y + o->full_area.height) {
			panel_h = pg.height; /* anchored at the bottom */
		}
		view_set_position(view, o->full_area.x + (o->full_area.width - geo.width) / 2,
			o->full_area.y + o->full_area.height - panel_h - geo.height);
		break;
	}
	default:
		break;
	}
}

/* ---- initial placement of normal windows --------------------------------- */

struct flwm_view *view_from_toplevel(struct flwm_server *server, struct wlr_xdg_toplevel *t) {
	struct flwm_view *v;
	wl_list_for_each(v, &server->views, link)
		if (v->xdg_toplevel == t) return v;
	return NULL;
}

struct flwm_view *view_parent(struct flwm_view *view) {
	if (is_x11(view)) return xwayland_view_parent(view);
	return view->xdg_toplevel->parent ? view_from_toplevel(view->server, view->xdg_toplevel->parent) : NULL;
}

void place_new_view(struct flwm_view *view) {
	struct flwm_server *server = view->server;
	struct wlr_box geo;
	content_geometry(view, &geo);
	int T = deco_top(view), B = deco_side(view);
	struct flwm_view *parent = view_parent(view);
	int x, y;
	/* X11 programs that place their own windows (with a position hint) */
	if (is_x11(view) && xwayland_view_position_hint(view, &x, &y)) {
		struct flwm_output *ho = output_at(server, x, y);
		if (ho) {
			struct wlr_box ua = ho->usable_area;
			if (y < ua.y + T) y = ua.y + T;
			if (x + geo.width > ua.x + ua.width) x = ua.x + ua.width - geo.width - B;
			if (x < ua.x + B) x = ua.x + B;
			view_set_position(view, x, y);
			view->placed = true;
			return;
		}
	}
	struct flwm_output *o = parent ? output_for_view(parent)
		: output_at(server, server->cursor->x, server->cursor->y);
	struct wlr_box ua = o ? o->usable_area : (struct wlr_box){0, 0, 1280, 720};
	/* a window larger than the work area (a panel takes some of the screen,
	 * which FLTK cannot know): ask it to fit, unless its size is fixed.
	 * Dialogs too: on a small screen (1024x600) a tall one would hang off
	 * the bottom with its buttons out of reach */
	if (!is_x11(view) && !view->xdg_toplevel->requested.maximized &&
			!view->xdg_toplevel->requested.fullscreen) {
		struct wlr_xdg_toplevel_state *cur = &view->xdg_toplevel->current;
		int aw = ua.width - 2 * B, ah = ua.height - T - B;
		bool fixed = cur->min_width > 0 && cur->min_width == cur->max_width &&
			cur->min_height > 0 && cur->min_height == cur->max_height;
		if (!fixed && aw > 0 && ah > 0 && (geo.width > aw || geo.height > ah)) {
			int w = geo.width > aw ? (cur->min_width > aw ? cur->min_width : aw) : geo.width;
			int h = geo.height > ah ? (cur->min_height > ah ? cur->min_height : ah) : geo.height;
			wlr_xdg_toplevel_set_size(view->xdg_toplevel, w, h);
			geo.width = w;
			geo.height = h;
		}
	}
	if (parent) {
		/* dialogs: centered over the parent */
		struct wlr_box pg;
		view_get_geometry(parent, &pg);
		x = pg.x + (pg.width - geo.width) / 2;
		y = pg.y + (pg.height - geo.height) / 2;
	} else {
		x = ua.x + (ua.width - geo.width) / 2;
		y = ua.y + T + (ua.height - T - B - geo.height) / 2;
		/* cascade if another window sits exactly there */
		for (int tries = 0; tries < 20; tries++) {
			bool clash = false;
			struct flwm_view *v;
			wl_list_for_each(v, &server->views, link) {
				if (v != view && v->mapped && v->role == FLWM_ROLE_NORMAL && view_on_current(v) &&
						abs(v->x - x) < 8 && abs(v->y - y) < 8)
					clash = true;
			}
			if (!clash) break;
			x += 32;
			y += 32;
		}
	}
	/* keep the title bar reachable */
	if (x + geo.width > ua.x + ua.width) x = ua.x + ua.width - geo.width - B;
	if (y + geo.height > ua.y + ua.height) y = ua.y + ua.height - geo.height - B;
	if (x < ua.x + B) x = ua.x + B;
	if (y < ua.y + T) y = ua.y + T;
	view_set_position(view, x, y);
	view->placed = true;
}
