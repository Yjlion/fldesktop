/*
 * fldesktop's FLTK front end for NetSurf: the core's tables. The windows,
 * drawing and text are done with FLTK in view.cpp, through nsfl_c.h.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <errno.h>
#include <sys/select.h>

#include "utils/config.h"
#include "utils/errors.h"
#include "utils/log.h"
#include "utils/messages.h"
#include "utils/filepath.h"
#include "utils/file.h"
#include "utils/nsoption.h"
#include "utils/nsurl.h"
#include "netsurf/misc.h"
#include "netsurf/netsurf.h"
#include "netsurf/window.h"
#include "netsurf/plotters.h"
#include "netsurf/plot_style.h"
#include "netsurf/layout.h"
#include "netsurf/bitmap.h"
#include "netsurf/fetch.h"
#include "netsurf/download.h"
#include "netsurf/clipboard.h"
#include "netsurf/search.h"
#include "netsurf/form.h"
#include "netsurf/keypress.h"
#include "netsurf/mouse.h"
#include "netsurf/browser_window.h"
#include "netsurf/url_db.h"
#include "netsurf/cookie_db.h"
#include "content/fetch.h"
#include "content/backing_store.h"
#include "content/hlcache.h"
#include "netsurf/content.h"
#include "desktop/browser_history.h"
#include "desktop/download.h"
#include "desktop/searchweb.h"
#include "desktop/search.h"
#include "desktop/textinput.h"
#include "netsurf/core_window.h"
#include "desktop/global_history.h"
#include "desktop/hotlist.h"
#include "desktop/cookie_manager.h"
#include "desktop/local_history.h"
#include "desktop/page-info.h"

#ifndef NETSURF_HOMEPAGE
#define NETSURF_HOMEPAGE "about:welcome"
#endif

#include "fltk/nsfl_c.h"
#include "fltk/schedule.h"
#include "fltk/filetype.h"

/* the C side names the same numbers as NetSurf */
_Static_assert(NSFL_MOUSE_PRESS_1 == BROWSER_MOUSE_PRESS_1 && NSFL_MOUSE_CLICK_2 == BROWSER_MOUSE_CLICK_2 &&
		       NSFL_MOUSE_DRAG_ON == BROWSER_MOUSE_DRAG_ON && NSFL_MOUSE_MOD_3 == BROWSER_MOUSE_MOD_3,
	       "mouse states");
_Static_assert(NSFL_KEY_PASTE == NS_KEY_PASTE && NSFL_KEY_DOWN == NS_KEY_DOWN &&
		       NSFL_KEY_PAGE_DOWN == NS_KEY_PAGE_DOWN && NSFL_KEY_REDO == NS_KEY_REDO,
	       "key codes");
_Static_assert((int)NSFL_POINTER_PROGRESS == (int)GUI_POINTER_PROGRESS && (int)NSFL_POINTER_CARET == (int)GUI_POINTER_CARET,
	       "pointer shapes");

static char **respaths;
static char *config_dir_s;
static char *urls_path; /* the visited addresses (url_file is not an option of every front end) */
static char *hotlist_path; /* the bookmarks */

/* ------------------------------------------------------------------ */
/* misc                                                                */

static void nsfl_quit(void)
{
	if (nsoption_charp(cookie_jar) != NULL)
		urldb_save_cookies(nsoption_charp(cookie_jar));
	if (urls_path != NULL)
		urldb_save(urls_path);
}

static nserror nsfl_launch(struct nsurl *url)
{
	nsfl_launch_url(nsurl_access(url));
	return NSERROR_OK;
}

static nserror nsfl_present_cookies(const char *search)
{
	nsfl_cookies_show(search);
	return NSERROR_OK;
}

static struct gui_misc_table misc_table = {
	.schedule = nsfl_schedule,
	.quit = nsfl_quit,
	.launch_url = nsfl_launch,
	.present_cookies = nsfl_present_cookies,
};

/* ------------------------------------------------------------------ */
/* windows                                                             */

static struct gui_window *win_create(struct browser_window *bw, struct gui_window *existing,
				     gui_window_create_flags flags)
{
	return nsfl_view_create(bw, existing, (flags & GW_CREATE_TAB) != 0, (flags & GW_CREATE_FOREGROUND) != 0);
}

static void win_destroy(struct gui_window *gw)
{
	nsfl_view_destroy(gw);
}

static nserror win_invalidate(struct gui_window *gw, const struct rect *r)
{
	if (r == NULL)
		nsfl_view_invalidate(gw, 1, 0, 0, 0, 0);
	else
		nsfl_view_invalidate(gw, 0, r->x0, r->y0, r->x1, r->y1);
	return NSERROR_OK;
}

static bool win_get_scroll(struct gui_window *gw, int *sx, int *sy)
{
	return nsfl_view_get_scroll(gw, sx, sy);
}

static nserror win_set_scroll(struct gui_window *gw, const struct rect *r)
{
	nsfl_view_set_scroll(gw, r->x0, r->y0);
	return NSERROR_OK;
}

static nserror win_get_dimensions(struct gui_window *gw, int *w, int *h)
{
	nsfl_view_get_dimensions(gw, w, h);
	return NSERROR_OK;
}

static nserror win_event(struct gui_window *gw, enum gui_window_event ev)
{
	switch (ev) {
	case GW_EVENT_UPDATE_EXTENT:
		nsfl_view_update_extent(gw);
		break;
	case GW_EVENT_REMOVE_CARET:
		nsfl_view_remove_caret(gw);
		break;
	case GW_EVENT_START_THROBBER:
		nsfl_view_throbber(gw, 1);
		break;
	case GW_EVENT_STOP_THROBBER:
		nsfl_view_throbber(gw, 0);
		break;
	case GW_EVENT_NEW_CONTENT:
		nsfl_view_new_content(gw);
		break;
	default:
		break;
	}
	return NSERROR_OK;
}

static void win_set_title(struct gui_window *gw, const char *title)
{
	nsfl_view_set_title(gw, title);
}

static nserror win_set_url(struct gui_window *gw, struct nsurl *url)
{
	nsfl_view_set_url(gw, nsurl_access(url));
	return NSERROR_OK;
}

static void win_set_status(struct gui_window *gw, const char *text)
{
	nsfl_view_set_status(gw, text);
}

static void win_set_pointer(struct gui_window *gw, enum gui_pointer_shape shape)
{
	nsfl_view_set_pointer(gw, (int)shape);
}

static void win_place_caret(struct gui_window *gw, int x, int y, int height, const struct rect *clip)
{
	(void)clip;
	nsfl_view_place_caret(gw, x, y, height);
}

static void win_select_menu(struct gui_window *gw, struct form_control *control)
{
	enum { MAX_ITEMS = 1000 };
	const char **items = malloc(MAX_ITEMS * sizeof(char *));
	bool *selected = malloc(MAX_ITEMS * sizeof(bool));
	int n = 0;
	struct form_option *o;
	if (items == NULL || selected == NULL) {
		free(items);
		free(selected);
		return;
	}
	while (n < MAX_ITEMS && (o = form_select_get_option(control, n)) != NULL) {
		items[n] = o->text ? o->text : "";
		selected[n] = o->selected;
		n++;
	}
	int chosen = nsfl_view_select_menu(gw, items, selected, n);
	free(items);
	free(selected);
	if (chosen >= 0)
		form_select_process_selection(control, chosen);
}

static void win_file_gadget(struct gui_window *gw, struct hlcache_handle *hl, struct form_control *gadget)
{
	(void)hl;
	char *path = nsfl_choose_file();
	if (path != NULL) {
		browser_window_set_gadget_filename(nsfl_view_bw(gw), gadget, path);
		free(path);
	}
}

static struct gui_window_table window_table = {
	.create = win_create,
	.destroy = win_destroy,
	.invalidate = win_invalidate,
	.get_scroll = win_get_scroll,
	.set_scroll = win_set_scroll,
	.get_dimensions = win_get_dimensions,
	.event = win_event,
	.set_title = win_set_title,
	.set_url = win_set_url,
	.set_status = win_set_status,
	.set_pointer = win_set_pointer,
	.place_caret = win_place_caret,
	.create_form_select_menu = win_select_menu,
	.file_gadget_open = win_file_gadget,
};

/* ------------------------------------------------------------------ */
/* downloads                                                           */

struct gui_download_window {
	FILE *f;
	char *path;
};

static struct gui_download_window *dl_create(struct download_context *ctx, struct gui_window *parent)
{
	(void)parent;
	char *path = nsfl_download_path(download_context_get_filename(ctx), download_context_get_mime_type(ctx),
					download_context_get_total_length(ctx));
	if (path == NULL)
		return NULL;
	struct gui_download_window *dw = calloc(1, sizeof *dw);
	if (dw == NULL) {
		free(path);
		return NULL;
	}
	dw->path = path;
	dw->f = fopen(path, "wb");
	if (dw->f == NULL) {
		nsfl_download_done(path, 0, strerror(errno));
		free(path);
		free(dw);
		return NULL;
	}
	return dw;
}

static nserror dl_data(struct gui_download_window *dw, const char *data, unsigned int size)
{
	if (fwrite(data, 1, size, dw->f) != size)
		return NSERROR_SAVE_FAILED;
	return NSERROR_OK;
}

static void dl_finish(struct gui_download_window *dw, int ok, const char *error)
{
	int closed = fclose(dw->f) == 0;
	nsfl_download_done(dw->path, ok && closed, error ? error : (closed ? NULL : strerror(errno)));
	free(dw->path);
	free(dw);
}

static void dl_error(struct gui_download_window *dw, const char *msg)
{
	dl_finish(dw, 0, msg);
}

static void dl_done(struct gui_download_window *dw)
{
	dl_finish(dw, 1, NULL);
}

static struct gui_download_table download_table = {
	.create = dl_create,
	.data = dl_data,
	.error = dl_error,
	.done = dl_done,
};

/* ------------------------------------------------------------------ */
/* clipboard, search                                                   */

static void clip_get(char **buffer, size_t *length)
{
	nsfl_clipboard_get(buffer, length);
}

static void clip_set(const char *buffer, size_t length, nsclipboard_styles styles[], int n_styles)
{
	(void)styles;
	(void)n_styles;
	nsfl_clipboard_set(buffer, length);
}

static struct gui_clipboard_table clipboard_table = {
	.get = clip_get,
	.set = clip_set,
};

static void search_status(bool found, void *p)
{
	nsfl_search_status(p, found);
}

static struct gui_search_table search_table = {
	.status = search_status,
};

/* ------------------------------------------------------------------ */
/* fetching, bitmaps                                                   */

static struct nsurl *fetch_resource_url(const char *path)
{
	char buf[PATH_MAX];
	nsurl *url = NULL;
	netsurf_path_to_nsurl(filepath_sfind(respaths, buf, path), &url);
	return url;
}

static struct gui_fetch_table fetch_table = {
	.filetype = nsfl_fetch_filetype,
	.get_resource_url = fetch_resource_url,
};

static void *bm_create(int w, int h, enum gui_bitmap_flags flags)
{
	return nsfl_bitmap_create(w, h, (flags & BITMAP_CLEAR) != 0);
}

static nserror bm_render(struct bitmap *bitmap, struct hlcache_handle *content)
{
	(void)bitmap;
	(void)content;
	return NSERROR_NOT_IMPLEMENTED; /* thumbnails: not used */
}

static struct gui_bitmap_table bitmap_table = {
	.create = bm_create,
	.destroy = nsfl_bitmap_destroy,
	.set_opaque = nsfl_bitmap_set_opaque,
	.get_opaque = nsfl_bitmap_get_opaque,
	.get_buffer = nsfl_bitmap_buffer,
	.get_rowstride = nsfl_bitmap_rowstride,
	.get_width = nsfl_bitmap_width,
	.get_height = nsfl_bitmap_height,
	.modified = nsfl_bitmap_modified,
	.render = bm_render,
};

/* ------------------------------------------------------------------ */
/* text layout                                                         */

static int fstyle_italic(const plot_font_style_t *f)
{
	return (f->flags & (FONTF_ITALIC | FONTF_OBLIQUE)) != 0;
}

static nserror lay_width(const plot_font_style_t *f, const char *s, size_t len, int *width)
{
	*width = nsfl_text_width(f->family, f->weight, fstyle_italic(f), f->size, s, len);
	return NSERROR_OK;
}

static nserror lay_position(const plot_font_style_t *f, const char *s, size_t len, int x, size_t *off,
			    int *actual_x)
{
	*off = nsfl_text_offset(f->family, f->weight, fstyle_italic(f), f->size, s, len, x, 0, actual_x);
	return NSERROR_OK;
}

static nserror lay_split(const plot_font_style_t *f, const char *s, size_t len, int x, size_t *off,
			 int *actual_x)
{
	*off = nsfl_text_offset(f->family, f->weight, fstyle_italic(f), f->size, s, len, x, 1, actual_x);
	return NSERROR_OK;
}

static struct gui_layout_table layout_table = {
	.width = lay_width,
	.position = lay_position,
	.split = lay_split,
};

/* ------------------------------------------------------------------ */
/* plotters                                                            */

/* NetSurf's colours are 0xBBGGRR */
static uint32_t rgb(colour c)
{
	return ((c & 0xff) << 16) | (c & 0xff00) | ((c >> 16) & 0xff);
}

static int stroke_w(const plot_style_t *s)
{
	int w = plot_style_fixed_to_int(s->stroke_width);
	return w < 1 ? 1 : w;
}

static nserror p_clip(const struct redraw_context *ctx, const struct rect *c)
{
	(void)ctx;
	nsfl_plot_clip(c->x0, c->y0, c->x1, c->y1);
	return NSERROR_OK;
}

static nserror p_arc(const struct redraw_context *ctx, const plot_style_t *s, int x, int y, int r, int a1,
		     int a2)
{
	(void)ctx;
	nsfl_plot_arc(x, y, r, a1, a2, stroke_w(s), rgb(s->fill_type != PLOT_OP_TYPE_NONE ? s->fill_colour
											 : s->stroke_colour));
	return NSERROR_OK;
}

static nserror p_disc(const struct redraw_context *ctx, const plot_style_t *s, int x, int y, int r)
{
	(void)ctx;
	nsfl_plot_disc(x, y, r, s->fill_type != PLOT_OP_TYPE_NONE, rgb(s->fill_colour), s->stroke_type,
		       rgb(s->stroke_colour));
	return NSERROR_OK;
}

static nserror p_line(const struct redraw_context *ctx, const plot_style_t *s, const struct rect *l)
{
	(void)ctx;
	nsfl_plot_line(l->x0, l->y0, l->x1, l->y1, s->stroke_type, stroke_w(s), rgb(s->stroke_colour));
	return NSERROR_OK;
}

static nserror p_rect(const struct redraw_context *ctx, const plot_style_t *s, const struct rect *r)
{
	(void)ctx;
	nsfl_plot_rect(r->x0, r->y0, r->x1, r->y1, s->fill_type != PLOT_OP_TYPE_NONE, rgb(s->fill_colour),
		       s->stroke_type, stroke_w(s), rgb(s->stroke_colour));
	return NSERROR_OK;
}

static nserror p_polygon(const struct redraw_context *ctx, const plot_style_t *s, const int *p, unsigned int n)
{
	(void)ctx;
	nsfl_plot_polygon(p, n, rgb(s->fill_colour));
	return NSERROR_OK;
}

static nserror p_path(const struct redraw_context *ctx, const plot_style_t *s, const float *p, unsigned int n,
		      const float t[6])
{
	(void)ctx;
	nsfl_plot_path(p, n, t, s->fill_colour != NS_TRANSPARENT && s->fill_type != PLOT_OP_TYPE_NONE,
		       rgb(s->fill_colour), s->stroke_colour != NS_TRANSPARENT ? s->stroke_type : PLOT_OP_TYPE_NONE,
		       stroke_w(s), rgb(s->stroke_colour));
	return NSERROR_OK;
}

static nserror p_bitmap(const struct redraw_context *ctx, struct bitmap *b, int x, int y, int w, int h,
			colour bg, bitmap_flags_t flags)
{
	(void)ctx;
	(void)bg;
	if (w <= 0 || h <= 0)
		return NSERROR_OK;
	nsfl_plot_bitmap(b, x, y, w, h, (flags & BITMAPF_REPEAT_X) != 0, (flags & BITMAPF_REPEAT_Y) != 0);
	return NSERROR_OK;
}

static nserror p_text(const struct redraw_context *ctx, const plot_font_style_t *f, int x, int y,
		      const char *text, size_t len)
{
	(void)ctx;
	nsfl_plot_text(f->family, f->weight, fstyle_italic(f), f->size, rgb(f->foreground), x, y, text, len);
	return NSERROR_OK;
}

static const struct plotter_table plotters = {
	.clip = p_clip,
	.arc = p_arc,
	.disc = p_disc,
	.line = p_line,
	.rectangle = p_rect,
	.polygon = p_polygon,
	.path = p_path,
	.bitmap = p_bitmap,
	.text = p_text,
	.option_knockout = true,
};

/* ------------------------------------------------------------------ */
/* the core                                                            */

static nserror set_defaults(struct nsoption_s *defaults)
{
	(void)defaults;
	char *p = NULL;
	if (netsurf_mkpath(&p, NULL, 2, config_dir_s, "Cookies") == NSERROR_OK) {
		nsoption_setnull_charp(cookie_file, strdup(p));
		nsoption_setnull_charp(cookie_jar, p);
	}
	return NSERROR_OK;
}

static const char *const *languages(void)
{
	static const char *langv[3];
	static char lang[64];
	const char *l = getenv("LANGUAGE");
	if (l == NULL || *l == '\0')
		l = getenv("LC_ALL");
	if (l == NULL || *l == '\0')
		l = getenv("LC_MESSAGES");
	if (l == NULL || *l == '\0')
		l = getenv("LANG");
	int n = 0;
	if (l != NULL && *l != '\0') {
		snprintf(lang, sizeof lang, "%s", l);
		lang[strcspn(lang, "_.:@")] = '\0'; /* de_DE.UTF-8 -> de */
		if (lang[0] != '\0')
			langv[n++] = lang;
	}
	langv[n++] = "en";
	langv[n] = NULL;
	return langv;
}

int nsfl_core_init(const char *resources, const char *config_dir, const char *cache_dir, int *argc, char **argv)
{
	static struct netsurf_table table = {
		.misc = &misc_table,
		.window = &window_table,
		.download = &download_table,
		.clipboard = &clipboard_table,
		.fetch = &fetch_table,
		.search = &search_table,
		.bitmap = &bitmap_table,
		.layout = &layout_table,
	};
	table.llcache = filesystem_llcache_table;
	if (netsurf_register(&table) != NSERROR_OK)
		return -1;

	static const bitmap_fmt_t fmt = {.layout = BITMAP_LAYOUT_R8G8B8A8, .pma = false};
	bitmap_set_format(&fmt);

	config_dir_s = strdup(config_dir);
	if (netsurf_mkpath(&urls_path, NULL, 2, config_dir, "URLs") != NSERROR_OK)
		urls_path = NULL;
	char **pathv = filepath_path_to_strvec(resources);
	respaths = filepath_generate(pathv, languages());
	filepath_free_strvec(pathv);

	nslog_init(NULL, argc, argv);
	if (nsoption_init(set_defaults, &nsoptions, &nsoptions_default) != NSERROR_OK)
		return -1;
	char *choices = NULL;
	if (netsurf_mkpath(&choices, NULL, 2, config_dir, "Choices") == NSERROR_OK) {
		nsoption_read(choices, nsoptions);
		free(choices);
	}
	nsoption_commandline(argc, argv, nsoptions);

	char *messages = filepath_find(respaths, "Messages");
	if (messages != NULL) {
		messages_add_from_file(messages);
		free(messages);
	}
	if (netsurf_init(cache_dir) != NSERROR_OK)
		return -1;

	char buf[PATH_MAX];
	nsfl_fetch_filetype_init(filepath_sfinddef(respaths, buf, "mime.types", "/etc/"));
	if (urls_path != NULL)
		urldb_load(urls_path);
	if (nsoption_charp(cookie_file) != NULL)
		urldb_load_cookies(nsoption_charp(cookie_file));

	char *engines = filepath_find(respaths, "SearchEngines");
	if (engines != NULL) {
		search_web_init(engines);
		free(engines);
	}
	search_web_select_provider(nsoption_int(search_provider));
	/* the bookmarks: kept in the Hotlist file, saved as they change */
	if (netsurf_mkpath(&hotlist_path, NULL, 2, config_dir, "Hotlist") == NSERROR_OK)
		hotlist_init(hotlist_path, hotlist_path);
	return 0;
}

int nsfl_core_poll(void (*watch)(int fd, int read, int write))
{
	int ms = nsfl_schedule_run();
	fd_set r, w, e;
	int maxfd = -1;
	if (fetch_fdset(&r, &w, &e, &maxfd) == NSERROR_OK)
		for (int fd = 0; fd <= maxfd; fd++) {
			int rd = FD_ISSET(fd, &r) || FD_ISSET(fd, &e), wr = FD_ISSET(fd, &w);
			if (rd || wr)
				watch(fd, rd, wr);
		}
	return ms;
}

void nsfl_core_finish(void)
{
	if (hotlist_path != NULL)
		hotlist_fini();
	netsurf_exit();
	nsoption_finalise(nsoptions, nsoptions_default);
	nsfl_fetch_filetype_fin();
	nslog_finalise();
	if (respaths != NULL) {
		for (char **s = respaths; *s != NULL; s++)
			free(*s);
		free(respaths);
		respaths = NULL;
	}
}

/* ------------------------------------------------------------------ */
/* browser windows, for the FLTK side                                  */

static nsurl *make_url(const char *s)
{
	nsurl *url = NULL;
	if (s == NULL || *s == '\0')
		s = nsoption_charp(homepage_url) != NULL && *nsoption_charp(homepage_url) ? nsoption_charp(homepage_url)
											  : NETSURF_HOMEPAGE;
	if (nsurl_create(s, &url) != NSERROR_OK)
		return NULL;
	return url;
}

int nsfl_bw_open(const char *s, struct browser_window *existing, int tab)
{
	nsurl *url = make_url(s);
	if (url == NULL)
		return -1;
	int flags = BW_CREATE_HISTORY;
	if (existing != NULL && tab)
		flags |= BW_CREATE_TAB;
	nserror err = browser_window_create(flags, url, NULL, existing, NULL);
	nsurl_unref(url);
	return err == NSERROR_OK ? 0 : -1;
}

int nsfl_bw_navigate(struct browser_window *bw, const char *s)
{
	nsurl *url = make_url(s);
	if (url == NULL)
		return -1;
	nserror err = browser_window_navigate(bw, url, NULL, BW_NAVIGATE_HISTORY, NULL, NULL, NULL);
	nsurl_unref(url);
	return err == NSERROR_OK ? 0 : -1;
}

char *nsfl_omni(const char *text)
{
	nsurl *url = NULL;
	if (search_web_omni(text, SEARCH_WEB_OMNI_NONE, &url) != NSERROR_OK)
		return NULL;
	char *s = strdup(nsurl_access(url));
	nsurl_unref(url);
	return s;
}

void nsfl_bw_destroy(struct browser_window *bw)
{
	browser_window_destroy(bw);
}

void nsfl_bw_redraw(struct browser_window *bw, int x, int y, int cx0, int cy0, int cx1, int cy1)
{
	struct rect clip = {.x0 = cx0, .y0 = cy0, .x1 = cx1, .y1 = cy1};
	struct redraw_context ctx = {.interactive = true, .background_images = true, .plot = &plotters};
	browser_window_redraw(bw, x, y, &clip, &ctx);
}

int nsfl_bw_extent(struct browser_window *bw, int *w, int *h)
{
	return browser_window_get_extents(bw, true, w, h) == NSERROR_OK ? 0 : -1;
}

void nsfl_bw_reformat(struct browser_window *bw)
{
	browser_window_schedule_reformat(bw);
}

void nsfl_bw_mouse_click(struct browser_window *bw, int state, int x, int y)
{
	browser_window_mouse_click(bw, (browser_mouse_state)state, x, y);
}

void nsfl_bw_mouse_track(struct browser_window *bw, int state, int x, int y)
{
	browser_window_mouse_track(bw, (browser_mouse_state)state, x, y);
}

bool nsfl_bw_key(struct browser_window *bw, uint32_t key)
{
	return browser_window_key_press(bw, key);
}

bool nsfl_bw_scroll_at(struct browser_window *bw, int x, int y, int dx, int dy)
{
	return browser_window_scroll_at_point(bw, x, y, dx, dy);
}

void nsfl_bw_remove_caret(struct browser_window *bw)
{
	browser_window_remove_caret(bw, true);
}

bool nsfl_bw_can_back(struct browser_window *bw)
{
	return browser_window_history_back_available(bw);
}

bool nsfl_bw_can_forward(struct browser_window *bw)
{
	return browser_window_history_forward_available(bw);
}

void nsfl_bw_back(struct browser_window *bw)
{
	browser_window_history_back(bw, false);
}

void nsfl_bw_forward(struct browser_window *bw)
{
	browser_window_history_forward(bw, false);
}

void nsfl_bw_reload(struct browser_window *bw)
{
	browser_window_reload(bw, true);
}

void nsfl_bw_stop(struct browser_window *bw)
{
	browser_window_stop(bw);
}

void nsfl_bw_set_scale(struct browser_window *bw, float scale)
{
	browser_window_set_scale(bw, scale, true);
}

float nsfl_bw_get_scale(struct browser_window *bw)
{
	return browser_window_get_scale(bw);
}

void nsfl_bw_features(struct browser_window *bw, int x, int y, char **link, char **image)
{
	struct browser_window_features f = {0};
	*link = NULL;
	*image = NULL;
	if (browser_window_get_features(bw, x, y, &f) != NSERROR_OK)
		return;
	if (f.link != NULL)
		*link = strdup(nsurl_access(f.link));
	if (f.object != NULL) {
		nsurl *u = hlcache_handle_get_url(f.object);
		if (u != NULL)
			*image = strdup(nsurl_access(u));
	}
}

void nsfl_bw_download(struct browser_window *bw, const char *s)
{
	nsurl *url = NULL;
	if (nsurl_create(s, &url) != NSERROR_OK)
		return;
	browser_window_navigate(bw, url, browser_window_access_url(bw), BW_NAVIGATE_DOWNLOAD, NULL, NULL, NULL);
	nsurl_unref(url);
}

void nsfl_bw_search(struct browser_window *bw, void *ctx, const char *text, bool forwards, bool match_case)
{
	search_flags_t f = forwards ? SEARCH_FLAG_FORWARDS : SEARCH_FLAG_BACKWARDS;
	if (match_case)
		f |= SEARCH_FLAG_CASE_SENSITIVE;
	f |= SEARCH_FLAG_SHOWALL;
	browser_window_search(bw, ctx, f, text);
}

void nsfl_bw_search_clear(struct browser_window *bw)
{
	browser_window_search_clear(bw);
}

char *nsfl_bw_selection(struct browser_window *bw)
{
	return browser_window_get_selection(bw);
}

char *nsfl_bw_title(struct browser_window *bw)
{
	const char *t = browser_window_get_title(bw);
	return strdup(t ? t : "");
}

char *nsfl_bw_url(struct browser_window *bw)
{
	nsurl *u = browser_window_access_url(bw);
	return strdup(u ? nsurl_access(u) : "");
}

/* ------------------------------------------------------------------ */
/* core windows: the lists and panels the core draws itself            */

static nserror cw_invalidate(struct core_window *cw, const struct rect *r)
{
	if (r == NULL)
		nsfl_cw_invalidate(cw, 1, 0, 0, 0, 0);
	else
		nsfl_cw_invalidate(cw, 0, r->x0, r->y0, r->x1, r->y1);
	return NSERROR_OK;
}

static nserror cw_update_size(struct core_window *cw, int w, int h)
{
	nsfl_cw_update_size(cw, w, h);
	return NSERROR_OK;
}

static nserror cw_set_scroll(struct core_window *cw, int x, int y)
{
	nsfl_cw_set_scroll(cw, x, y);
	return NSERROR_OK;
}

static nserror cw_get_scroll(const struct core_window *cw, int *x, int *y)
{
	nsfl_cw_get_scroll((void *)cw, x, y);
	return NSERROR_OK;
}

static nserror cw_get_dimensions(const struct core_window *cw, int *w, int *h)
{
	nsfl_cw_get_dimensions((void *)cw, w, h);
	return NSERROR_OK;
}

static nserror cw_drag_status(struct core_window *cw, core_window_drag_status ds)
{
	(void)cw;
	(void)ds;
	return NSERROR_OK;
}

static struct core_window_callback_table cw_table = {
	.invalidate = cw_invalidate,
	.update_size = cw_update_size,
	.set_scroll = cw_set_scroll,
	.get_scroll = cw_get_scroll,
	.get_window_dimensions = cw_get_dimensions,
	.drag_status = cw_drag_status,
};

void *nsfl_cw_open(int kind, void *cw, struct browser_window *bw)
{
	static int one; /* the session of the windows the core keeps only once */
	nserror err = NSERROR_BAD_PARAMETER;
	void *session = &one;
	switch (kind) {
	case NSFL_CW_HISTORY:
		err = global_history_init(&cw_table, cw);
		break;
	case NSFL_CW_BOOKMARKS:
		err = hotlist_manager_init(&cw_table, cw);
		break;
	case NSFL_CW_COOKIES:
		err = cookie_manager_init(&cw_table, cw);
		break;
	case NSFL_CW_LOCAL_HISTORY: {
		struct local_history_session *s = NULL;
		err = local_history_init(&cw_table, cw, bw, &s);
		session = s;
		break;
	}
	case NSFL_CW_PAGE_INFO: {
		struct page_info *pi = NULL;
		err = page_info_create(&cw_table, cw, bw, &pi);
		session = pi;
		break;
	}
	}
	return err == NSERROR_OK ? session : NULL;
}

void nsfl_cw_close(int kind, void *s)
{
	switch (kind) {
	case NSFL_CW_HISTORY: global_history_fini(); break;
	case NSFL_CW_BOOKMARKS: hotlist_manager_fini(); break;
	case NSFL_CW_COOKIES: cookie_manager_fini(); break;
	case NSFL_CW_LOCAL_HISTORY: local_history_fini(s); break;
	case NSFL_CW_PAGE_INFO: page_info_destroy(s); break;
	}
}

void nsfl_cw_redraw(int kind, void *s, int x, int y, int cx0, int cy0, int cx1, int cy1)
{
	struct rect clip = {.x0 = cx0, .y0 = cy0, .x1 = cx1, .y1 = cy1};
	struct redraw_context ctx = {.interactive = true, .background_images = true, .plot = &plotters};
	switch (kind) {
	case NSFL_CW_HISTORY: global_history_redraw(x, y, &clip, &ctx); break;
	case NSFL_CW_BOOKMARKS: hotlist_redraw(x, y, &clip, &ctx); break;
	case NSFL_CW_COOKIES: cookie_manager_redraw(x, y, &clip, &ctx); break;
	case NSFL_CW_LOCAL_HISTORY: local_history_redraw(s, x, y, &clip, &ctx); break;
	case NSFL_CW_PAGE_INFO: page_info_redraw(s, x, y, &clip, &ctx); break;
	}
}

bool nsfl_cw_mouse(int kind, void *s, int state, int x, int y)
{
	bool did = false;
	switch (kind) {
	case NSFL_CW_HISTORY: global_history_mouse_action(state, x, y); break;
	case NSFL_CW_BOOKMARKS: hotlist_mouse_action(state, x, y); break;
	case NSFL_CW_COOKIES: cookie_manager_mouse_action(state, x, y); break;
	case NSFL_CW_LOCAL_HISTORY:
		/* a click on an entry goes there */
		local_history_mouse_action(s, state, x, y);
		did = (state & (BROWSER_MOUSE_CLICK_1 | BROWSER_MOUSE_CLICK_2)) != 0;
		break;
	case NSFL_CW_PAGE_INFO: page_info_mouse_action(s, state, x, y, &did); break;
	}
	return did;
}

bool nsfl_cw_key(int kind, void *s, uint32_t key)
{
	switch (kind) {
	case NSFL_CW_HISTORY: return global_history_keypress(key);
	case NSFL_CW_BOOKMARKS: return hotlist_keypress(key);
	case NSFL_CW_COOKIES: return cookie_manager_keypress(key);
	case NSFL_CW_LOCAL_HISTORY: return local_history_keypress(s, key);
	case NSFL_CW_PAGE_INFO: return page_info_keypress(s, (int32_t)key);
	}
	return false;
}

bool nsfl_cw_size(int kind, void *s, int *w, int *h)
{
	switch (kind) {
	case NSFL_CW_LOCAL_HISTORY: return local_history_get_size(s, w, h) == NSERROR_OK;
	case NSFL_CW_PAGE_INFO: return page_info_get_size(s, w, h) == NSERROR_OK;
	}
	return false;
}

void nsfl_cw_tree(int kind, int expand, int only_folders)
{
	nserror (*ex)(bool) = NULL, (*co)(bool) = NULL;
	switch (kind) {
	case NSFL_CW_HISTORY: ex = global_history_expand, co = global_history_contract; break;
	case NSFL_CW_BOOKMARKS: ex = hotlist_expand, co = hotlist_contract; break;
	case NSFL_CW_COOKIES: ex = cookie_manager_expand, co = cookie_manager_contract; break;
	default: return;
	}
	if (expand)
		ex(only_folders != 0);
	else
		co(only_folders == 0); /* contract(all) */
}

void nsfl_cookies_search(const char *text)
{
	cookie_manager_set_search_string(text);
}

void nsfl_bookmarks_add_folder(void)
{
	hotlist_add_folder(NULL, false, 0);
}

void nsfl_bookmarks_edit(void)
{
	hotlist_edit_selection();
}

int nsfl_bw_bookmarked(struct browser_window *bw)
{
	nsurl *url = browser_window_access_url(bw);
	return url != NULL && hotlist_has_url(url);
}

int nsfl_bw_bookmark(struct browser_window *bw, int add)
{
	nsurl *url = browser_window_access_url(bw);
	if (url == NULL)
		return -1;
	if (!add) {
		hotlist_remove_url(url);
		return 0;
	}
	return hotlist_add_url(url) == NSERROR_OK ? 0 : -1;
}

int nsfl_bw_page_state(struct browser_window *bw)
{
	switch (browser_window_get_page_info_state(bw)) {
	case PAGE_STATE_INTERNAL: return NSFL_PAGE_INTERNAL;
	case PAGE_STATE_LOCAL: return NSFL_PAGE_LOCAL;
	case PAGE_STATE_INSECURE: return NSFL_PAGE_INSECURE;
	case PAGE_STATE_SECURE_OVERRIDE:
	case PAGE_STATE_SECURE_ISSUES: return NSFL_PAGE_WARNING;
	case PAGE_STATE_SECURE: return NSFL_PAGE_SECURE;
	default: return NSFL_PAGE_INTERNAL;
	}
}
