/* A small ext-workspace-v1 server for wlroots older than 0.20, which has no
 * wlr_ext_workspace_v1: one group on every output, with numbered workspaces
 * that can be activated. workspace.c uses wlroots' own on 0.20 and later. */
#ifndef FLWM_EXT_WORKSPACE_H
#define FLWM_EXT_WORKSPACE_H

#include <stdbool.h>
#include <wayland-server-core.h>

struct wlr_output;
struct flwm_ews;

/* activate(index, data) runs for each activate request a client commits */
struct flwm_ews *flwm_ews_create(struct wl_display *display, void (*activate)(int index, void *data), void *data);
void flwm_ews_destroy(struct flwm_ews *ews);
/* the number of workspaces and the active one; clients get the changes at once */
void flwm_ews_set(struct flwm_ews *ews, int count, int active);
void flwm_ews_output_enter(struct flwm_ews *ews, struct wlr_output *output);
void flwm_ews_output_leave(struct flwm_ews *ews, struct wlr_output *output);

#endif
