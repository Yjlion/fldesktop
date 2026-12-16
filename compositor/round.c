/* Rounded window corners (wm.ini [appearance] corner_radius).
 *
 * wlr_scene cannot clip a buffer to a rounded shape, and fl-wm uses no
 * renderer of its own, so the bottom corners of a window's content are cut
 * with the scene alone: the client's own buffer node stays where it is, for
 * input, damage and frame callbacks, but is drawn with opacity 0; the same
 * buffer is shown through a few more buffer nodes instead: one for all but
 * the bottom `r` rows, and one for each of those rows, narrowed by the arc.
 * They share the client's texture, so this costs a few nodes and no copies,
 * and works with every renderer (GLES2, Vulkan and pixman). The edges are
 * not antialiased. The top corners are the title bar's (decor.c), the frame
 * around the bottom ones is decor.c's bottom border.
 *
 * Only windows fl-wm decorates are rounded, while they are neither maximized,
 * snapped nor fullscreen, and only when their surface is the window (no
 * client-side shadow around it). */
#define _POSIX_C_SOURCE 200809L
#include <stdlib.h>
#include <string.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/log.h>

#include "round_geom.h"
#include "server.h"
#include "view_internal.h"

int view_corner_radius(struct flwm_view *view) {
	int r = view->server->config.corner_radius;
	if (r <= 0 || !view->ssd || !view->mapped || view->minimized || view->fullscreen || view->maximized ||
			view->snap != FLWM_SNAP_NONE || view->role != FLWM_ROLE_NORMAL)
		return 0;
	return r;
}

static bool no_input(struct wlr_scene_buffer *buffer, double *sx, double *sy) {
	(void)buffer;
	(void)sx;
	(void)sy;
	return false;
}

struct find_main {
	struct wlr_surface *surface;
	struct wlr_scene_buffer *found;
};

static void find_main_iter(struct wlr_scene_buffer *buffer, int sx, int sy, void *data) {
	struct find_main *f = data;
	struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(buffer);
	if (ss && ss->surface == f->surface) f->found = buffer;
}

static void round_drop(struct flwm_view *view) {
	struct flwm_round *rd = &view->round;
	if (rd->tree) wlr_scene_node_destroy(&rd->tree->node);
	free(rd->strips);
	if (rd->main) {
		wl_list_remove(&rd->main_destroy.link);
		wlr_scene_buffer_set_opacity(rd->main, rd->opacity);
	}
	memset(rd, 0, sizeof *rd);
}

static void main_destroyed(struct wl_listener *l, void *data) {
	struct flwm_round *rd = wl_container_of(l, rd, main_destroy);
	wl_list_remove(&rd->main_destroy.link);
	rd->main = NULL;
	/* the strips go with the next update (view_round_update) */
	rd->stale = true;
}

void view_round_finish(struct flwm_view *view) { round_drop(view); }

void view_round_set_opacity(struct flwm_view *view, float opacity) {
	struct flwm_round *rd = &view->round;
	rd->opacity = opacity;
	if (!rd->main) return;
	wlr_scene_buffer_set_opacity(rd->main, 0);
	for (int i = 0; i < rd->nstrips; i++) wlr_scene_buffer_set_opacity(rd->strips[i], opacity);
}

/* whether the whole surface is opaque (most windows): then the strips are
 * opaque too, and the windows below them need not be drawn */
static bool fully_opaque(struct wlr_scene_buffer *b, int w, int h) {
	return pixman_region32_contains_rectangle(&b->opaque_region, &(pixman_box32_t){0, 0, w, h}) == PIXMAN_REGION_IN;
}

void view_round_update(struct flwm_view *view) {
	struct flwm_round *rd = &view->round;
	if (rd->stale) round_drop(view);
	int r = view_corner_radius(view);
	struct wlr_surface *surface = view->surface_tree ? view_surface(view) : NULL;
	if (r <= 0 || !surface) {
		if (rd->tree) round_drop(view);
		return;
	}
	struct find_main f = {surface, NULL};
	wlr_scene_node_for_each_buffer(&view->surface_tree->node, find_main_iter, &f);
	struct wlr_scene_buffer *m = f.found;
	if (!m || !m->buffer || m->transform != WL_OUTPUT_TRANSFORM_NORMAL) {
		if (rd->tree) round_drop(view);
		return;
	}
	/* the surface must be the window: no client-side shadow to cut */
	struct wlr_box geo;
	content_geometry(view, &geo);
	int w = m->dst_width ? m->dst_width : surface->current.width;
	int h = m->dst_height ? m->dst_height : surface->current.height;
	if (geo.x != 0 || geo.y != 0 || geo.width != w || geo.height != h || w <= 2 * r || h <= 2 * r) {
		if (rd->tree) round_drop(view);
		return;
	}
	int mx, my, tx, ty;
	wlr_scene_node_coords(&m->node, &mx, &my);
	wlr_scene_node_coords(&view->tree->node, &tx, &ty);
	mx -= tx;
	my -= ty;
	struct wlr_fbox src = m->src_box;
	if (wlr_fbox_empty(&src)) src = (struct wlr_fbox){0, 0, m->buffer->width, m->buffer->height};
	bool opaque = fully_opaque(m, w, h);

	if (rd->main != m) {
		round_drop(view);
		rd->main = m;
		rd->main_destroy.notify = main_destroyed;
		wl_signal_add(&m->node.events.destroy, &rd->main_destroy);
		rd->opacity = m->opacity;
	}
	if (rd->tree && rd->buffer == m->buffer && rd->r == r && rd->w == w && rd->h == h && rd->x == mx && rd->y == my &&
			rd->opaque == opaque && !memcmp(&rd->src, &src, sizeof src))
		return;

	if (!rd->tree || rd->r != r || rd->w != w || rd->h != h) {
		/* the shape changed: the strips again */
		if (rd->tree) wlr_scene_node_destroy(&rd->tree->node);
		free(rd->strips);
		rd->tree = wlr_scene_tree_create(view->tree);
		/* just below the surfaces: popups and subsurfaces stay above */
		wlr_scene_node_place_below(&rd->tree->node, &view->surface_tree->node);
		struct round_strip strips[ROUND_MAX_STRIPS];
		rd->nstrips = round_strips(w, h, r, strips, ROUND_MAX_STRIPS);
		rd->strips = calloc((size_t)rd->nstrips, sizeof *rd->strips);
		memcpy(rd->shape, strips, sizeof(struct round_strip) * (size_t)rd->nstrips);
		for (int i = 0; i < rd->nstrips; i++) {
			struct wlr_scene_buffer *s = wlr_scene_buffer_create(rd->tree, NULL);
			s->point_accepts_input = no_input;
			rd->strips[i] = s;
		}
	}
	double fx = src.width / w, fy = src.height / h;
	for (int i = 0; i < rd->nstrips; i++) {
		struct wlr_scene_buffer *s = rd->strips[i];
		struct round_strip *st = &rd->shape[i];
		wlr_scene_buffer_set_buffer(s, m->buffer);
		wlr_scene_buffer_set_source_box(s, &(struct wlr_fbox){
			src.x + st->x * fx, src.y + st->y * fy, st->w * fx, st->h * fy});
		wlr_scene_buffer_set_dest_size(s, st->w, st->h);
		wlr_scene_buffer_set_filter_mode(s, m->filter_mode);
		wlr_scene_node_set_position(&s->node, mx + st->x, my + st->y);
		pixman_region32_t op;
		pixman_region32_init_rect(&op, 0, 0, opaque ? st->w : 0, opaque ? st->h : 0);
		wlr_scene_buffer_set_opaque_region(s, &op);
		pixman_region32_fini(&op);
		wlr_scene_buffer_set_opacity(s, rd->opacity);
	}
	wlr_scene_buffer_set_opacity(m, 0);
	rd->buffer = m->buffer;
	rd->r = r;
	rd->w = w;
	rd->h = h;
	rd->x = mx;
	rd->y = my;
	rd->src = src;
	rd->opaque = opaque;
}

void views_round_update(struct flwm_server *server) {
	struct flwm_view *v;
	wl_list_for_each(v, &server->views, link) view_round_update(v);
}
