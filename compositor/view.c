/* fl-wm toplevel windows ("views") */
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

/* ---- geometry helpers -------------------------------------------------- */

int deco_top(struct flwm_view *v) {
	return (v->ssd && !v->fullscreen && v->role == FLWM_ROLE_NORMAL)
		? decor_title_height(v->server) + decor_border(v->server) : 0;
}

int deco_side(struct flwm_view *v) {
	return (v->ssd && !v->fullscreen && v->role == FLWM_ROLE_NORMAL) ? decor_border(v->server) : 0;
}

bool view_is_normal(struct flwm_view *view) {
	return view->role == FLWM_ROLE_NORMAL;
}

bool is_x11(struct flwm_view *view) {
	return view->type == FLWM_VIEW_XWAYLAND;
}

/* ---- what differs between xdg and X11 windows ---------------------------- */

struct wlr_surface *view_surface(struct flwm_view *view) {
	return is_x11(view) ? xwayland_view_surface(view) : view->xdg_toplevel->base->surface;
}

const char *view_title(struct flwm_view *view) {
	return is_x11(view) ? xwayland_view_title(view) : view->xdg_toplevel->title;
}

const char *view_app_id(struct flwm_view *view) {
	return is_x11(view) ? xwayland_view_app_id(view) : view->xdg_toplevel->app_id;
}

const char *view_title_or(struct flwm_view *view, const char *fallback) {
	const char *t = view_title(view);
	return t ? t : fallback;
}

/* the content geometry relative to the surface */
void content_geometry(struct flwm_view *view, struct wlr_box *geo) {
	if (is_x11(view)) {
		*geo = (struct wlr_box){0, 0, 0, 0};
		xwayland_view_size(view, &geo->width, &geo->height);
	} else {
		flwm_xdg_geometry(view->xdg_toplevel->base, geo);
	}
}

/* ready for configure events (xdg: after the initial commit) */
bool view_initialized(struct flwm_view *view) {
	return is_x11(view) || view->xdg_toplevel->base->initialized;
}

/* asks the client for a new content size (X11: at the current position) */
void view_configure_size(struct flwm_view *view, int w, int h) {
	if (is_x11(view)) xwayland_view_configure(view, view->x, view->y, w, h);
	else wlr_xdg_toplevel_set_size(view->xdg_toplevel, w, h);
}

void view_set_activated(struct flwm_view *view, bool activated) {
	if (is_x11(view)) xwayland_view_activate(view, activated);
	else wlr_xdg_toplevel_set_activated(view->xdg_toplevel, activated);
}

void view_send_maximized(struct flwm_view *view, bool maximized) {
	if (is_x11(view)) xwayland_view_set_maximized(view, maximized);
	else wlr_xdg_toplevel_set_maximized(view->xdg_toplevel, maximized);
}

void view_send_fullscreen(struct flwm_view *view, bool fullscreen) {
	if (is_x11(view)) xwayland_view_set_fullscreen(view, fullscreen);
	else wlr_xdg_toplevel_set_fullscreen(view->xdg_toplevel, fullscreen);
}

/* re-sends the current state (a client asked for the one it has) */
void view_reconfigure(struct flwm_view *view) {
	if (is_x11(view)) {
		xwayland_view_move(view, view->x, view->y);
	} else {
		wlr_xdg_surface_schedule_configure(view->xdg_toplevel->base);
	}
}

void view_get_geometry(struct flwm_view *view, struct wlr_box *box) {
	struct wlr_box geo;
	content_geometry(view, &geo);
	box->x = view->x;
	box->y = view->y;
	box->width = geo.width;
	box->height = geo.height;
}

void update_surface_offset(struct flwm_view *view) {
	if (!view->surface_tree) return; /* an X11 window between unmap and map */
	struct wlr_box geo;
	content_geometry(view, &geo);
	wlr_scene_node_set_position(&view->surface_tree->node, -geo.x, -geo.y);
}

void view_set_position(struct flwm_view *view, int x, int y) {
	bool moved = view->x != x || view->y != y;
	view->x = x;
	view->y = y;
	wlr_scene_node_set_position(&view->tree->node, x, y);
	update_surface_offset(view);
	/* X11 clients place their menus from where they think they are */
	if (is_x11(view) && moved) xwayland_view_move(view, x, y);
}

struct flwm_view *view_focused(struct flwm_server *server) {
	struct wlr_surface *s = server->seat->keyboard_state.focused_surface;
	if (!s) return NULL;
	struct flwm_view *view;
	wl_list_for_each(view, &server->views, link)
		if (view_surface(view) == s) return view;
	return NULL;
}

struct flwm_view *view_find_role(struct flwm_server *server, enum flwm_role role) {
	struct flwm_view *view;
	wl_list_for_each(view, &server->views, link)
		if (view->role == role && view->mapped) return view;
	return NULL;
}

/* ---- shell role detection ------------------------------------------------ */

static const struct {
	const char *app_id;
	const char *exe;
	enum flwm_role role;
} shell_roles[] = {
	{"fldesktop.panel", "fl-panel", FLWM_ROLE_PANEL},
	{"fldesktop.desktop", "fl-desktop", FLWM_ROLE_DESKTOP},
	{"fldesktop.launcher", "fl-launcher", FLWM_ROLE_LAUNCHER},
	{"fldesktop.osd", "fl-panel", FLWM_ROLE_OSD},
	{"fldesktop.osk", "fl-osk", FLWM_ROLE_OSK},
	{"fldesktop.panel-popup", "fl-panel", FLWM_ROLE_POPUP},
	{"fldesktop.notification", "fl-panel", FLWM_ROLE_NOTIFY},
	{"fldesktop.notification", "fl-notifyd", FLWM_ROLE_NOTIFY},
	{"fldesktop.lock", "fl-lock", FLWM_ROLE_LOCK},
	{"fldesktop.snip", "fl-snip", FLWM_ROLE_SNIP},
};

bool flwm_client_exe_is(struct flwm_server *server, struct wl_client *client, const char *exe) {
	if (getenv("FLWM_TRUST_SHELL")) return true;
	pid_t pid;
	uid_t uid;
	gid_t gid;
	wl_client_get_credentials(client, &pid, &uid, &gid);
	char link[64], path[PATH_MAX];
	snprintf(link, sizeof link, "/proc/%d/exe", (int)pid);
	ssize_t n = readlink(link, path, sizeof path - 1);
	if (n <= 0) return false;
	path[n] = 0;
	char *slash = strrchr(path, '/');
	if (!slash || (exe && strcmp(slash + 1, exe) != 0)) return false;
	*slash = 0;
	return !strcmp(path, server->exe_dir) || !strcmp(path, FLD_BINDIR);
}

void view_detect_role(struct flwm_view *view) {
	/* FLTK does not set an app_id on borderless windows, so the shell clients
	 * may also identify themselves with their title; the executable check
	 * below keeps other programs from claiming a shell role. */
	const char *app_id = view->xdg_toplevel->app_id;
	const char *title = view->xdg_toplevel->title;
	if (view->role_checked || (!app_id && !title)) return;
	view->role_checked = true;
	const char *foreign = NULL; /* a role whose program did not match */
	for (size_t i = 0; i < sizeof shell_roles / sizeof shell_roles[0]; i++) {
		const char *want = shell_roles[i].app_id;
		if (shell_roles[i].role == FLWM_ROLE_POPUP) {
			/* "fldesktop.panel-popup@x1-x2": the button it belongs to */
			int a1, a2, b1, b2;
			bool by_id = flwm_popup_title(app_id, &a1, &a2), by_title = flwm_popup_title(title, &b1, &b2);
			if (!by_id && !by_title) continue;
			view->popup_x1 = by_title ? b1 : a1;
			view->popup_x2 = by_title ? b2 : a2;
		} else if (!(app_id && !strcmp(app_id, want)) && !(title && !strcmp(title, want))) {
			continue;
		}
		struct wl_client *client = wl_resource_get_client(view->xdg_toplevel->resource);
		if (!flwm_client_exe_is(view->server, client, shell_roles[i].exe)) {
			/* a later entry may give the role to another program
			 * (notifications: fl-panel or fl-notifyd) */
			foreign = want;
			continue;
		}
		/* the lock role only for the locker fl-wm started itself */
		if (shell_roles[i].role == FLWM_ROLE_LOCK && !lock_client_is_locker(view->server, client)) {
			wlr_log(WLR_INFO, "%s from a process fl-wm did not start; treating as normal", want);
			return;
		}
		view->role = shell_roles[i].role;
		struct wlr_scene_tree *layer = view->server->layer_views;
		switch (view->role) {
		case FLWM_ROLE_DESKTOP: layer = view->server->layer_background; break;
		case FLWM_ROLE_PANEL: layer = view->server->layer_top; break;
		case FLWM_ROLE_LAUNCHER:
		case FLWM_ROLE_OSD:
		case FLWM_ROLE_OSK:
		case FLWM_ROLE_NOTIFY:
		case FLWM_ROLE_POPUP: layer = view->server->layer_overlay; break;
		case FLWM_ROLE_LOCK: layer = view->server->layer_lock; break;
		case FLWM_ROLE_SNIP: layer = view->server->layer_popups; break;
		default: break;
		}
		wlr_scene_node_reparent(&view->tree->node, layer);
		wlr_log(WLR_DEBUG, "shell client %s gets role %d", want, view->role);
		return;
	}
	if (foreign) wlr_log(WLR_INFO, "%s claimed by a foreign program; treating as normal", foreign);
}

/* ---- focus & stacking ------------------------------------------------------ */

void view_raise(struct flwm_view *view) {
	wlr_scene_node_raise_to_top(&view->tree->node);
	if (is_x11(view)) xwayland_view_raise(view);
}

bool view_same_client(struct flwm_view *a, struct flwm_view *b) {
	/* all X11 programs share Xwayland's connection; the launcher is never one */
	if (is_x11(a) || is_x11(b)) return false;
	return wl_resource_get_client(a->xdg_toplevel->resource) ==
		wl_resource_get_client(b->xdg_toplevel->resource);
}

/* the modal dialog (xdg-dialog-v1) open over view, if any; nested ones too */
static struct flwm_view *modal_child(struct flwm_view *view) {
#if FLWM_WLR_AT_LEAST(0, 19)
	for (int depth = 0; depth < 8 && view && !is_x11(view); depth++) {
		struct flwm_view *child = NULL, *v;
		wl_list_for_each(v, &view->server->views, link) {
			if (!v->mapped || is_x11(v) || v->xdg_toplevel->parent != view->xdg_toplevel) continue;
			struct wlr_xdg_dialog_v1 *d = wlr_xdg_dialog_v1_try_from_wlr_xdg_toplevel(v->xdg_toplevel);
			if (d && d->modal) {
				child = v;
				break;
			}
		}
		if (!child) return depth ? view : NULL;
		view = child;
	}
	return view;
#else
	(void)view;
	return NULL;
#endif
}

/* the window the panel kept active is not active any more */
void release_panel_kept(struct flwm_server *server) {
	struct flwm_view *v = server->panel_kept_active;
	server->panel_kept_active = NULL;
	if (v && v->ftl) wlr_foreign_toplevel_handle_v1_set_activated(v->ftl, false);
}

void view_focus(struct flwm_view *view) {
	if (!view || !view->mapped) return;
	/* a window with a modal dialog gives the focus to the dialog */
	struct flwm_view *modal = modal_child(view);
	if (modal) {
		if (view->minimized) view_set_minimized(view, false);
		view_raise(view);
		view = modal;
	}
	struct flwm_server *server = view->server;
	/* while locked only the locker gets the keyboard */
	if (server->locked && view->role != FLWM_ROLE_LOCK) return;
	if (server->focused_layer && view->role != FLWM_ROLE_LOCK) return; /* an exclusive layer surface owns the keyboard */
	struct wlr_seat *seat = server->seat;
	/* a window of another workspace (taskbar, activation request) brings it up */
	if (!view_on_current(view)) workspace_switch(server, view->workspace);
	struct flwm_view *prev = view_focused(server);
	if (view->minimized) view_set_minimized(view, false);
	if (view->role == FLWM_ROLE_NORMAL || view->role == FLWM_ROLE_LAUNCHER ||
			view->role == FLWM_ROLE_POPUP || view->role == FLWM_ROLE_SNIP)
		view_raise(view);
	if (prev == view) return;
	/* X11 windows without keyboard input (ICCCM "no input") only come up */
	if (is_x11(view) && !xwayland_view_wants_focus(view)) return;

	/* the launcher closes itself when another window gets focus (not the panel,
	 * whose launcher button toggles it) */
	if (prev && prev->role == FLWM_ROLE_LAUNCHER && view->role != FLWM_ROLE_PANEL &&
			!view_same_client(prev, view)) /* its own dialogs (confirm shut down) keep it */
		view_close(prev);
	/* panel popups close as soon as anything else gets the focus */
	if (prev && prev->role == FLWM_ROLE_POPUP)
		view_close(prev);

	if (server->panel_kept_active == view) server->panel_kept_active = NULL;
	else release_panel_kept(server);
	if (prev) {
		view_set_activated(prev, false);
		if (prev->ftl) wlr_foreign_toplevel_handle_v1_set_activated(prev->ftl, false);
	}
	if (!server->cycling) {
		/* while Alt+Tab cycling the focus order stays fixed until the modifier is released */
		wl_list_remove(&view->link);
		wl_list_insert(&server->views, &view->link);
	}
	view_set_activated(view, true);
	if (view->ftl) wlr_foreign_toplevel_handle_v1_set_activated(view->ftl, true);
	wlr_log(WLR_DEBUG, "focus -> %s (role %d)", view_title_or(view, "?"), view->role);
	struct wlr_keyboard *keyboard = wlr_seat_get_keyboard(seat);
	if (keyboard)
		wlr_seat_keyboard_notify_enter(seat, view_surface(view),
			keyboard->keycodes, keyboard->num_keycodes, &keyboard->modifiers);
	else
		wlr_seat_keyboard_notify_enter(seat, view_surface(view), NULL, 0, NULL);
	if (prev) decor_update(prev);
	decor_update(view);
}

void view_focus_next_available(struct flwm_server *server) {
	if (server->quitting) return; /* the windows are being destroyed */
	struct flwm_view *v;
	wl_list_for_each(v, &server->views, link) {
		if (view_is_cyclable(v) && !v->minimized) {
			view_focus(v);
			return;
		}
	}
	/* nothing left: give the desktop the keyboard, or clear focus */
	struct flwm_view *desk = view_find_role(server, FLWM_ROLE_DESKTOP);
	struct flwm_layer_surface *desk_layer = layer_find_shell(server, FLWM_ROLE_DESKTOP);
	if (desk) view_focus(desk);
	else if (desk_layer) layer_focus(desk_layer);
	else wlr_seat_keyboard_notify_clear_focus(server->seat);
}

void view_unfocus_for_layer(struct flwm_server *server, struct flwm_layer_surface *ls) {
	struct flwm_view *prev = view_focused(server);
	if (ls->shell_role != FLWM_ROLE_PANEL) release_panel_kept(server);
	if (!prev) return;
	/* as when another window takes the focus: panel popups close, and the
	 * launcher too unless the panel (its button toggles it) was clicked */
	if (prev->role == FLWM_ROLE_POPUP ||
			(prev->role == FLWM_ROLE_LAUNCHER && ls->shell_role != FLWM_ROLE_PANEL)) {
		view_close(prev);
		return;
	}
	view_set_activated(prev, false);
	if (ls->shell_role == FLWM_ROLE_PANEL) server->panel_kept_active = prev;
	else if (prev->ftl) wlr_foreign_toplevel_handle_v1_set_activated(prev->ftl, false);
	decor_update(prev);
}

void view_init(struct flwm_server *server) {
	wl_list_init(&server->views);
	server->xdg_shell = wlr_xdg_shell_create(server->wl_display, 6);
	server->new_xdg_toplevel.notify = server_new_xdg_toplevel;
	wl_signal_add(&server->xdg_shell->events.new_toplevel, &server->new_xdg_toplevel);
	server->new_xdg_popup.notify = server_new_xdg_popup;
	wl_signal_add(&server->xdg_shell->events.new_popup, &server->new_xdg_popup);

	server->xdg_decoration_mgr = wlr_xdg_decoration_manager_v1_create(server->wl_display);
	server->new_toplevel_decoration.notify = server_new_toplevel_decoration;
	wl_signal_add(&server->xdg_decoration_mgr->events.new_toplevel_decoration,
		&server->new_toplevel_decoration);

	wl_list_init(&server->pointer_trackers);
	wl_global_create(server->wl_display, &fld_window_manager_v1_interface, 2, server, fldwin_bind);

	wl_list_init(&server->kde_decorations);
	server->kde_deco_mgr = wlr_server_decoration_manager_create(server->wl_display);
	wlr_server_decoration_manager_set_default_mode(server->kde_deco_mgr,
		WLR_SERVER_DECORATION_MANAGER_MODE_SERVER);
	server->new_kde_decoration.notify = server_new_kde_decoration;
	wl_signal_add(&server->kde_deco_mgr->events.new_decoration, &server->new_kde_decoration);
	/* wlroots checks that nobody listens any more when the display goes */
	server->kde_deco_mgr_destroy.notify = kde_deco_mgr_destroyed;
	wl_signal_add(&server->kde_deco_mgr->events.destroy, &server->kde_deco_mgr_destroy);

	server->foreign_toplevel_mgr = wlr_foreign_toplevel_manager_v1_create(server->wl_display);

	server->xdg_activation = wlr_xdg_activation_v1_create(server->wl_display);
	server->request_activate.notify = xdg_activation_request;
	wl_signal_add(&server->xdg_activation->events.request_activate, &server->request_activate);

#if FLWM_WLR_AT_LEAST(0, 19)
	/* modal dialogs keep the focus from their parent (view_focus) */
	wlr_xdg_wm_dialog_v1_create(server->wl_display, 1);
	struct wlr_xdg_toplevel_icon_manager_v1 *icons =
		wlr_xdg_toplevel_icon_manager_v1_create(server->wl_display, 1);
	server->set_toplevel_icon.notify = set_toplevel_icon;
	wl_signal_add(&icons->events.set_icon, &server->set_toplevel_icon);
	server->toplevel_icon_mgr = icons;
#endif
}

void view_finish(struct flwm_server *server) {
#if FLWM_WLR_AT_LEAST(0, 19)
	if (server->toplevel_icon_mgr) wl_list_remove(&server->set_toplevel_icon.link);
#else
	(void)server;
#endif
}

/* ---- interactive move / resize ------------------------------------------- */

void view_begin_interactive(struct flwm_view *view, enum flwm_cursor_mode mode, uint32_t edges) {
	struct flwm_server *server = view->server;
	if (view->fullscreen) return;
	if (mode == FLWM_CURSOR_RESIZE && view->maximized) return;
	if (mode == FLWM_CURSOR_RESIZE) view->snap = FLWM_SNAP_NONE; /* resized by hand: no longer a half */
	/* a maximized or snapped window: a drop-snap later restores the geometry
	 * it had before, not where the drag put it */
	bool from_saved = mode == FLWM_CURSOR_MOVE && (view->maximized || view->snap != FLWM_SNAP_NONE) &&
		view->saved.width > 0;
	struct wlr_box saved = view->saved;
	if (mode == FLWM_CURSOR_MOVE && view->snap != FLWM_SNAP_NONE) {
		/* back to the size it had, keeping the pointer at the same relative x */
		struct wlr_box cur;
		view_get_geometry(view, &cur);
		double rel = cur.width > 0 ? (server->cursor->x - cur.x) / cur.width : 0.5;
		view->snap = FLWM_SNAP_NONE;
		int w = view->saved.width > 0 ? view->saved.width : cur.width;
		if (view->saved.width > 0) view_configure_size(view, view->saved.width, view->saved.height);
		view_set_position(view, (int)(server->cursor->x - rel * w), (int)server->cursor->y + deco_top(view) / 2);
	}
	if (mode == FLWM_CURSOR_MOVE && view->maximized) {
		/* un-maximize, keeping the pointer at the same relative x in the title */
		struct wlr_box cur;
		view_get_geometry(view, &cur);
		double rel = cur.width > 0 ? (server->cursor->x - cur.x) / cur.width : 0.5;
		view_set_maximized(view, false);
		int w = view->saved.width > 0 ? view->saved.width : cur.width;
		int x = (int)(server->cursor->x - rel * w);
		int y = (int)server->cursor->y + deco_top(view) / 2;
		view_set_position(view, x, y);
	}
	server->grabbed_view = view;
	server->cursor_mode = mode;
	if (mode == FLWM_CURSOR_MOVE) {
		if (from_saved) server->drag_from = saved;
		else view_get_geometry(view, &server->drag_from);
		server->grab_x = server->cursor->x - view->x;
		server->grab_y = server->cursor->y - view->y;
	} else {
		struct wlr_box geo;
		view_get_geometry(view, &geo);
		double border_x = geo.x + ((edges & WLR_EDGE_RIGHT) ? geo.width : 0);
		double border_y = geo.y + ((edges & WLR_EDGE_BOTTOM) ? geo.height : 0);
		server->grab_x = server->cursor->x - border_x;
		server->grab_y = server->cursor->y - border_y;
		server->grab_geobox = geo;
		server->resize_edges = edges;
		if (!is_x11(view)) wlr_xdg_toplevel_set_resizing(view->xdg_toplevel, true);
	}
}

void view_dump_windows(struct flwm_server *server) {
	const char *dir = getenv("XDG_RUNTIME_DIR");
	if (!dir) return;
	char path[PATH_MAX], tmp[PATH_MAX + 8];
	snprintf(path, sizeof path, "%s/fl-wm-windows", dir);
	snprintf(tmp, sizeof tmp, "%s.tmp", path);
	FILE *f = fopen(tmp, "w");
	if (!f) return;
	struct flwm_view *v;
	/* server->views is in stacking order, topmost first */
	wl_list_for_each(v, &server->views, link) {
		if (!view_is_cyclable(v) || v->minimized) continue;
		struct wlr_box geo;
		content_geometry(v, &geo);
		int T = deco_top(v), B = deco_side(v);
		const char *title = view_title_or(v, "");
		fprintf(f, "%d %d %d %d ", v->x - B, v->y - T, geo.width + 2 * B, geo.height + T + B);
		for (const char *c = title; *c; c++) fputc(*c == '\n' ? ' ' : *c, f);
		fputc('\n', f);
	}
	fclose(f);
	rename(tmp, path);
}
