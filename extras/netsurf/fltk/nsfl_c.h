/*
 * fldesktop's FLTK front end for NetSurf: the plain C boundary between the
 * core's tables (gui.c, which includes NetSurf's C headers) and the FLTK side
 * (view.cpp; NetSurf's headers are C99 that C++ does not take).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef NSFL_C_H
#define NSFL_C_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

struct browser_window;

/* NetSurf's browser_mouse_state bits (gui.c checks they match) */
#define NSFL_MOUSE_PRESS_1 (1 << 0)
#define NSFL_MOUSE_PRESS_2 (1 << 1)
#define NSFL_MOUSE_CLICK_1 (1 << 2)
#define NSFL_MOUSE_CLICK_2 (1 << 3)
#define NSFL_MOUSE_DOUBLE_CLICK (1 << 4)
#define NSFL_MOUSE_TRIPLE_CLICK (1 << 5)
#define NSFL_MOUSE_DRAG_1 (1 << 6)
#define NSFL_MOUSE_DRAG_2 (1 << 7)
#define NSFL_MOUSE_DRAG_ON (1 << 8)
#define NSFL_MOUSE_HOLDING_1 (1 << 9)
#define NSFL_MOUSE_HOLDING_2 (1 << 10)
#define NSFL_MOUSE_MOD_1 (1 << 11)
#define NSFL_MOUSE_MOD_2 (1 << 12)
#define NSFL_MOUSE_MOD_3 (1 << 13)

/* NetSurf's NS_KEY_* control codes (gui.c checks they match) */
#define NSFL_KEY_SELECT_ALL 1
#define NSFL_KEY_COPY_SELECTION 3
#define NSFL_KEY_DELETE_LEFT 8
#define NSFL_KEY_TAB 9
#define NSFL_KEY_NL 10
#define NSFL_KEY_SHIFT_TAB 11
#define NSFL_KEY_CR 13
#define NSFL_KEY_PASTE 22
#define NSFL_KEY_CUT_SELECTION 24
#define NSFL_KEY_CLEAR_SELECTION 26
#define NSFL_KEY_ESCAPE 27
#define NSFL_KEY_LEFT 28
#define NSFL_KEY_RIGHT 29
#define NSFL_KEY_UP 30
#define NSFL_KEY_DOWN 31
#define NSFL_KEY_DELETE_RIGHT 127
#define NSFL_KEY_LINE_START 128
#define NSFL_KEY_LINE_END 129
#define NSFL_KEY_TEXT_START 130
#define NSFL_KEY_TEXT_END 131
#define NSFL_KEY_WORD_LEFT 132
#define NSFL_KEY_DELETE_WORD_LEFT 133
#define NSFL_KEY_WORD_RIGHT 134
#define NSFL_KEY_DELETE_WORD_RIGHT 135
#define NSFL_KEY_PAGE_UP 136
#define NSFL_KEY_PAGE_DOWN 137
#define NSFL_KEY_UNDO 140
#define NSFL_KEY_REDO 141

/* NetSurf's gui_pointer_shape, in its order */
enum nsfl_pointer {
	NSFL_POINTER_DEFAULT, NSFL_POINTER_POINT, NSFL_POINTER_CARET, NSFL_POINTER_MENU,
	NSFL_POINTER_UP, NSFL_POINTER_DOWN, NSFL_POINTER_LEFT, NSFL_POINTER_RIGHT,
	NSFL_POINTER_RU, NSFL_POINTER_LD, NSFL_POINTER_LU, NSFL_POINTER_RD,
	NSFL_POINTER_CROSS, NSFL_POINTER_MOVE, NSFL_POINTER_WAIT, NSFL_POINTER_HELP,
	NSFL_POINTER_NO_DROP, NSFL_POINTER_NOT_ALLOWED, NSFL_POINTER_PROGRESS
};

/* stroke types (NetSurf's plot_operation_type_t) */
#define NSFL_STROKE_NONE 0
#define NSFL_STROKE_SOLID 1
#define NSFL_STROKE_DOT 2
#define NSFL_STROKE_DASH 3

/* ------------------------------------------------------------------ */
/* The core, for the FLTK side (gui.c)                                 */

/* Sets up the core: resources (Messages, CSS, SearchEngines...), the
 * configuration (Choices, Cookies, URLs) and the cache directory.
 * Returns 0 on success. */
int nsfl_core_init(const char *resources, const char *config_dir, const char *cache_dir, int *argc, char **argv);
/* Runs what is due; returns the milliseconds to the next scheduled job (-1:
 * none) and reports the fetchers' file descriptors through watch(). */
int nsfl_core_poll(void (*watch)(int fd, int read, int write));
void nsfl_core_finish(void);

/* opens url (or the home page for NULL) in a new browser window; with
 * existing and tab set, as a tab next to it */
int nsfl_bw_open(const char *url, struct browser_window *existing, int tab);
int nsfl_bw_navigate(struct browser_window *bw, const char *url);
/* text typed in an address bar as a URL: an address or a web search */
char *nsfl_omni(const char *text);
void nsfl_bw_destroy(struct browser_window *bw);
void nsfl_bw_redraw(struct browser_window *bw, int x, int y, int cx0, int cy0, int cx1, int cy1);
int nsfl_bw_extent(struct browser_window *bw, int *w, int *h);
void nsfl_bw_reformat(struct browser_window *bw);
void nsfl_bw_mouse_click(struct browser_window *bw, int state, int x, int y);
void nsfl_bw_mouse_track(struct browser_window *bw, int state, int x, int y);
bool nsfl_bw_key(struct browser_window *bw, uint32_t key);
bool nsfl_bw_scroll_at(struct browser_window *bw, int x, int y, int dx, int dy);
void nsfl_bw_remove_caret(struct browser_window *bw);
bool nsfl_bw_can_back(struct browser_window *bw);
bool nsfl_bw_can_forward(struct browser_window *bw);
void nsfl_bw_back(struct browser_window *bw);
void nsfl_bw_forward(struct browser_window *bw);
void nsfl_bw_reload(struct browser_window *bw);
void nsfl_bw_stop(struct browser_window *bw);
void nsfl_bw_set_scale(struct browser_window *bw, float scale);
float nsfl_bw_get_scale(struct browser_window *bw);
/* the link and the image at x, y (document coordinates); free() them */
void nsfl_bw_features(struct browser_window *bw, int x, int y, char **link, char **image);
/* saves the address (a link or an image) to a file: a download */
void nsfl_bw_download(struct browser_window *bw, const char *url);
void nsfl_bw_search(struct browser_window *bw, void *ctx, const char *text, bool forwards, bool match_case);
void nsfl_bw_search_clear(struct browser_window *bw);
/* the selected text (free() it), or NULL */
char *nsfl_bw_selection(struct browser_window *bw);
/* the page's title and address (free() them) */
char *nsfl_bw_title(struct browser_window *bw);
char *nsfl_bw_url(struct browser_window *bw);

/* the security of a page (NetSurf's browser_window_page_info_state) */
enum nsfl_page_state { NSFL_PAGE_INTERNAL, NSFL_PAGE_LOCAL, NSFL_PAGE_INSECURE, NSFL_PAGE_WARNING, NSFL_PAGE_SECURE };
int nsfl_bw_page_state(struct browser_window *bw);
/* bookmarks: is the page one, and add (1) or remove (0) it; 0 on success */
int nsfl_bw_bookmarked(struct browser_window *bw);
int nsfl_bw_bookmark(struct browser_window *bw, int add);

/* Core windows: the lists and panels the core draws itself, in a widget of
 * the FLTK side (corewindow.cpp). cw is that widget; the session that open
 * returns (NULL: failed) goes to the other calls. History, Bookmarks and
 * Cookies exist once; local history and page info once per page. */
enum nsfl_cw_kind { NSFL_CW_HISTORY, NSFL_CW_BOOKMARKS, NSFL_CW_COOKIES, NSFL_CW_LOCAL_HISTORY, NSFL_CW_PAGE_INFO };
void *nsfl_cw_open(int kind, void *cw, struct browser_window *bw);
void nsfl_cw_close(int kind, void *session);
/* x, y: where the content's origin is in the window; the clip in content
 * coordinates */
void nsfl_cw_redraw(int kind, void *session, int x, int y, int cx0, int cy0, int cx1, int cy1);
/* true when the click did something that closes the window (page info,
 * local history) */
bool nsfl_cw_mouse(int kind, void *session, int state, int x, int y);
bool nsfl_cw_key(int kind, void *session, uint32_t key);
/* the size the content wants (local history, page info) */
bool nsfl_cw_size(int kind, void *session, int *w, int *h);
/* expand (or collapse) the tree; only_folders: only the folders (expand),
 * not all levels (collapse) */
void nsfl_cw_tree(int kind, int expand, int only_folders);
void nsfl_cookies_search(const char *text);
void nsfl_bookmarks_add_folder(void);
void nsfl_bookmarks_edit(void);

/* ------------------------------------------------------------------ */
/* The FLTK side, for the core (view.cpp, corewindow.cpp)              */

/* a core window's widget: what the core asks of it */
void nsfl_cw_invalidate(void *cw, int all, int x0, int y0, int x1, int y1);
void nsfl_cw_update_size(void *cw, int w, int h);
void nsfl_cw_set_scroll(void *cw, int x, int y);
void nsfl_cw_get_scroll(void *cw, int *x, int *y);
void nsfl_cw_get_dimensions(void *cw, int *w, int *h);
/* the core asks for the cookie manager (page info's cookies line) */
void nsfl_cookies_show(const char *search);

/* a gui_window: the View for bw. existing: the opener's View, or NULL */
void *nsfl_view_create(struct browser_window *bw, void *existing, int tab, int foreground);
void nsfl_view_destroy(void *view);
/* the browser_window a View shows */
struct browser_window *nsfl_view_bw(void *view);
void nsfl_view_invalidate(void *view, int all, int x0, int y0, int x1, int y1);
bool nsfl_view_get_scroll(void *view, int *sx, int *sy);
void nsfl_view_set_scroll(void *view, int x, int y);
void nsfl_view_get_dimensions(void *view, int *w, int *h);
void nsfl_view_update_extent(void *view);
void nsfl_view_throbber(void *view, int on);
void nsfl_view_new_content(void *view);
void nsfl_view_set_title(void *view, const char *title);
void nsfl_view_set_url(void *view, const char *url);
void nsfl_view_set_status(void *view, const char *text);
void nsfl_view_set_pointer(void *view, int shape);
void nsfl_view_place_caret(void *view, int x, int y, int h);
void nsfl_view_remove_caret(void *view);
/* a <select>: the chosen item, or -1 */
int nsfl_view_select_menu(void *view, const char *const *items, const bool *selected, int n);
/* a file for an <input type=file> (free() it), or NULL */
char *nsfl_choose_file(void);
void nsfl_search_status(void *ctx, bool found);

/* downloads: where to save (free() it; NULL cancels) and the end */
char *nsfl_download_path(const char *name, const char *mime, unsigned long long size);
void nsfl_download_done(const char *path, int ok, const char *error);

void nsfl_clipboard_set(const char *text, size_t len);
/* the text pasted last (the core asks after NSFL_KEY_PASTE); malloc'd */
void nsfl_clipboard_get(char **text, size_t *len);
void nsfl_launch_url(const char *url);

/* drawing, in window coordinates; colours are 0xRRGGBB */
void nsfl_plot_clip(int x0, int y0, int x1, int y1);
void nsfl_plot_rect(int x0, int y0, int x1, int y1, int fill, uint32_t fill_rgb, int stroke_type, int stroke_w,
                    uint32_t stroke_rgb);
void nsfl_plot_line(int x0, int y0, int x1, int y1, int stroke_type, int stroke_w, uint32_t rgb);
void nsfl_plot_polygon(const int *p, unsigned n, uint32_t fill_rgb);
void nsfl_plot_path(const float *p, unsigned n, const float t[6], int fill, uint32_t fill_rgb, int stroke_type,
                    int stroke_w, uint32_t stroke_rgb);
void nsfl_plot_arc(int x, int y, int r, int a1, int a2, int stroke_w, uint32_t rgb);
void nsfl_plot_disc(int x, int y, int r, int fill, uint32_t fill_rgb, int stroke_type, uint32_t stroke_rgb);
void nsfl_plot_bitmap(void *bitmap, int x, int y, int w, int h, int repeat_x, int repeat_y);
/* family: NetSurf's plot_font_generic_family_t; size in 1/1024 pt */
void nsfl_plot_text(int family, int weight, int italic, int size, uint32_t rgb, int x, int y, const char *text,
                    size_t len);

/* text measuring for the layout */
int nsfl_text_width(int family, int weight, int italic, int size, const char *text, size_t len);
/* the byte offset in text nearest to x (split: the last space before x) */
size_t nsfl_text_offset(int family, int weight, int italic, int size, const char *text, size_t len, int x,
                        int split, int *actual_x);

/* bitmaps: RGBA, 8 bits each, not premultiplied */
void *nsfl_bitmap_create(int w, int h, int clear);
void nsfl_bitmap_destroy(void *b);
unsigned char *nsfl_bitmap_buffer(void *b);
size_t nsfl_bitmap_rowstride(void *b);
int nsfl_bitmap_width(void *b);
int nsfl_bitmap_height(void *b);
void nsfl_bitmap_set_opaque(void *b, bool opaque);
bool nsfl_bitmap_get_opaque(void *b);
void nsfl_bitmap_modified(void *b);

#ifdef __cplusplus
}
#endif

#endif
