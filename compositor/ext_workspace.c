/* ext-workspace-v1 for wlroots 0.18 and 0.19 (see ext_workspace.h).
 * Each client that binds the manager gets one group, which has entered every
 * output the client has bound, and one handle per workspace. Activate requests
 * are kept until the client commits them. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wayland-server-core.h>
#include <wlr/types/wlr_output.h>

#include "ext-workspace-v1-protocol.h"
#include "ext_workspace.h"

#define EWS_MAX 16

struct flwm_ews {
	struct wl_global *global;
	struct wl_list clients; /* ews_client.link */
	struct wl_list outputs; /* ews_output.link */
	int count, active;
	void (*activate)(int index, void *data);
	void *data;
	struct wl_listener display_destroy;
};

struct ews_client {
	struct wl_list link;
	struct flwm_ews *ews;
	struct wl_resource *manager;
	struct wl_resource *group; /* NULL once the client destroyed it */
	struct wl_resource *handles[EWS_MAX];
	int nhandles;
	int pending; /* the workspace to activate on commit, or -1 */
};

struct ews_output {
	struct wl_list link;
	struct flwm_ews *ews;
	struct wlr_output *output;
	struct wl_listener bind, destroy;
};

/* ---- requests -------------------------------------------------------------- */

static void resource_destroy(struct wl_client *client, struct wl_resource *resource) {
	(void)client;
	wl_resource_destroy(resource);
}

static void group_create_workspace(struct wl_client *client, struct wl_resource *resource, const char *name) {
	(void)client, (void)resource, (void)name; /* not offered: the count is set in Settings */
}

static const struct ext_workspace_group_handle_v1_interface group_impl = {
	.create_workspace = group_create_workspace,
	.destroy = resource_destroy,
};

static void group_resource_destroy(struct wl_resource *resource) {
	struct ews_client *c = wl_resource_get_user_data(resource);
	if (c) c->group = NULL;
}

static int handle_index(struct ews_client *c, struct wl_resource *resource) {
	if (!c) return -1;
	for (int i = 0; i < c->nhandles; i++)
		if (c->handles[i] == resource) return i;
	return -1;
}

static void handle_activate(struct wl_client *client, struct wl_resource *resource) {
	(void)client;
	struct ews_client *c = wl_resource_get_user_data(resource);
	int i = handle_index(c, resource);
	if (i >= 0) c->pending = i;
}

static void handle_noop(struct wl_client *client, struct wl_resource *resource) {
	(void)client, (void)resource;
}

static void handle_assign(struct wl_client *client, struct wl_resource *resource, struct wl_resource *group) {
	(void)client, (void)resource, (void)group;
}

static const struct ext_workspace_handle_v1_interface handle_impl = {
	.destroy = resource_destroy,
	.activate = handle_activate,
	.deactivate = handle_noop,
	.assign = handle_assign,
	.remove = handle_noop,
};

static void handle_resource_destroy(struct wl_resource *resource) {
	struct ews_client *c = wl_resource_get_user_data(resource);
	int i = handle_index(c, resource);
	if (i >= 0) c->handles[i] = NULL;
}

static void manager_commit(struct wl_client *client, struct wl_resource *resource) {
	(void)client;
	struct ews_client *c = wl_resource_get_user_data(resource);
	if (!c || c->pending < 0) return;
	int i = c->pending;
	c->pending = -1;
	if (i < c->ews->count && c->ews->activate) c->ews->activate(i, c->ews->data);
}

static void manager_stop(struct wl_client *client, struct wl_resource *resource) {
	(void)client;
	ext_workspace_manager_v1_send_finished(resource);
	wl_resource_destroy(resource);
}

static const struct ext_workspace_manager_v1_interface manager_impl = {
	.commit = manager_commit,
	.stop = manager_stop,
};

/* ---- events ---------------------------------------------------------------- */

static uint32_t state_of(struct ews_client *c, int i) {
	return i == c->ews->active ? EXT_WORKSPACE_HANDLE_V1_STATE_ACTIVE : 0;
}

/* gives the client handles for workspaces it does not have yet */
static void add_handles(struct ews_client *c) {
	struct wl_client *client = wl_resource_get_client(c->manager);
	uint32_t version = wl_resource_get_version(c->manager);
	int n = c->ews->count;
	for (int i = c->nhandles; i < n; i++) {
		struct wl_resource *h = wl_resource_create(client, &ext_workspace_handle_v1_interface, version, 0);
		if (!h) {
			wl_client_post_no_memory(client);
			return;
		}
		wl_resource_set_implementation(h, &handle_impl, c, handle_resource_destroy);
		c->handles[i] = h;
		c->nhandles = i + 1;
		ext_workspace_manager_v1_send_workspace(c->manager, h);
		char name[8];
		snprintf(name, sizeof name, "%d", i + 1);
		ext_workspace_handle_v1_send_id(h, name);
		ext_workspace_handle_v1_send_name(h, name);
		struct wl_array coords;
		wl_array_init(&coords);
		uint32_t *p = wl_array_add(&coords, sizeof *p);
		if (p) *p = (uint32_t)i;
		ext_workspace_handle_v1_send_coordinates(h, &coords);
		wl_array_release(&coords);
		ext_workspace_handle_v1_send_capabilities(h, EXT_WORKSPACE_HANDLE_V1_WORKSPACE_CAPABILITIES_ACTIVATE);
		ext_workspace_handle_v1_send_state(h, state_of(c, i));
		if (c->group) ext_workspace_group_handle_v1_send_workspace_enter(c->group, h);
	}
}

/* takes away the handles of workspaces that are gone */
static void remove_handles(struct ews_client *c) {
	int n = c->ews->count;
	for (int i = n; i < c->nhandles; i++) {
		struct wl_resource *h = c->handles[i];
		if (!h) continue;
		if (c->group) ext_workspace_group_handle_v1_send_workspace_leave(c->group, h);
		ext_workspace_handle_v1_send_removed(h);
		/* the client destroys it; until then it is inert */
		wl_resource_set_user_data(h, NULL);
		c->handles[i] = NULL;
	}
	if (c->nhandles > n) c->nhandles = n;
	if (c->pending >= n) c->pending = -1;
}

static void send_outputs(struct ews_client *c, struct wlr_output *output) {
	if (!c->group) return;
	struct wl_client *client = wl_resource_get_client(c->group);
	struct wl_resource *r;
	wl_resource_for_each(r, &output->resources) {
		if (wl_resource_get_client(r) == client) ext_workspace_group_handle_v1_send_output_enter(c->group, r);
	}
}

static void client_destroy(struct wl_resource *resource) {
	struct ews_client *c = wl_resource_get_user_data(resource);
	if (!c) return;
	if (c->group) wl_resource_set_user_data(c->group, NULL);
	for (int i = 0; i < c->nhandles; i++)
		if (c->handles[i]) wl_resource_set_user_data(c->handles[i], NULL);
	wl_list_remove(&c->link);
	free(c);
}

static void manager_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
	struct flwm_ews *ews = data;
	struct wl_resource *m = wl_resource_create(client, &ext_workspace_manager_v1_interface, version, id);
	if (!m) {
		wl_client_post_no_memory(client);
		return;
	}
	struct ews_client *c = calloc(1, sizeof *c);
	if (!c) {
		wl_resource_destroy(m);
		wl_client_post_no_memory(client);
		return;
	}
	c->ews = ews;
	c->manager = m;
	c->pending = -1;
	wl_list_insert(&ews->clients, &c->link);
	wl_resource_set_implementation(m, &manager_impl, c, client_destroy);

	c->group = wl_resource_create(client, &ext_workspace_group_handle_v1_interface, version, 0);
	if (!c->group) {
		wl_client_post_no_memory(client);
		return;
	}
	wl_resource_set_implementation(c->group, &group_impl, c, group_resource_destroy);
	ext_workspace_manager_v1_send_workspace_group(m, c->group);
	ext_workspace_group_handle_v1_send_capabilities(c->group, 0);
	struct ews_output *o;
	wl_list_for_each(o, &ews->outputs, link) send_outputs(c, o->output);
	add_handles(c);
	ext_workspace_manager_v1_send_done(m);
}

/* ---- outputs --------------------------------------------------------------- */

static void output_bind(struct wl_listener *listener, void *data) {
	struct ews_output *o = wl_container_of(listener, o, bind);
	struct wlr_output_event_bind *ev = data;
	struct wl_client *client = wl_resource_get_client(ev->resource);
	struct ews_client *c;
	wl_list_for_each(c, &o->ews->clients, link) {
		if (!c->group || wl_resource_get_client(c->group) != client) continue;
		ext_workspace_group_handle_v1_send_output_enter(c->group, ev->resource);
		ext_workspace_manager_v1_send_done(c->manager);
	}
}

static void output_free(struct ews_output *o) {
	wl_list_remove(&o->bind.link);
	wl_list_remove(&o->destroy.link);
	wl_list_remove(&o->link);
	free(o);
}

static void output_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct ews_output *o = wl_container_of(listener, o, destroy);
	output_free(o);
}

void flwm_ews_output_enter(struct flwm_ews *ews, struct wlr_output *output) {
	if (!ews) return;
	struct ews_output *o;
	wl_list_for_each(o, &ews->outputs, link)
		if (o->output == output) return;
	o = calloc(1, sizeof *o);
	if (!o) return;
	o->ews = ews;
	o->output = output;
	o->bind.notify = output_bind;
	wl_signal_add(&output->events.bind, &o->bind);
	o->destroy.notify = output_destroy;
	wl_signal_add(&output->events.destroy, &o->destroy);
	wl_list_insert(&ews->outputs, &o->link);
	struct ews_client *c;
	wl_list_for_each(c, &ews->clients, link) {
		send_outputs(c, output);
		ext_workspace_manager_v1_send_done(c->manager);
	}
}

void flwm_ews_output_leave(struct flwm_ews *ews, struct wlr_output *output) {
	if (!ews) return;
	struct ews_output *o, *tmp;
	wl_list_for_each_safe(o, tmp, &ews->outputs, link) {
		if (o->output != output) continue;
		struct ews_client *c;
		wl_list_for_each(c, &ews->clients, link) {
			if (!c->group) continue;
			struct wl_client *client = wl_resource_get_client(c->group);
			struct wl_resource *r;
			wl_resource_for_each(r, &output->resources) {
				if (wl_resource_get_client(r) == client) ext_workspace_group_handle_v1_send_output_leave(c->group, r);
			}
			ext_workspace_manager_v1_send_done(c->manager);
		}
		output_free(o);
	}
}

/* ---- state ----------------------------------------------------------------- */

void flwm_ews_set(struct flwm_ews *ews, int count, int active) {
	if (!ews) return;
	if (count < 1) count = 1;
	if (count > EWS_MAX) count = EWS_MAX;
	int old_active = ews->active;
	bool grew = count > ews->count, shrank = count < ews->count;
	if (!grew && !shrank && active == old_active) return;
	ews->count = count;
	ews->active = active;
	struct ews_client *c;
	wl_list_for_each(c, &ews->clients, link) {
		if (shrank) remove_handles(c);
		for (int i = 0; i < c->nhandles; i++) {
			if (!c->handles[i] || (i != old_active && i != active)) continue;
			ext_workspace_handle_v1_send_state(c->handles[i], state_of(c, i));
		}
		if (grew) add_handles(c);
		ext_workspace_manager_v1_send_done(c->manager);
	}
}

/* ---- lifetime -------------------------------------------------------------- */

static void display_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct flwm_ews *ews = wl_container_of(listener, ews, display_destroy);
	flwm_ews_destroy(ews);
}

struct flwm_ews *flwm_ews_create(struct wl_display *display, void (*activate)(int index, void *data), void *data) {
	struct flwm_ews *ews = calloc(1, sizeof *ews);
	if (!ews) return NULL;
	ews->global = wl_global_create(display, &ext_workspace_manager_v1_interface, 1, ews, manager_bind);
	if (!ews->global) {
		free(ews);
		return NULL;
	}
	wl_list_init(&ews->clients);
	wl_list_init(&ews->outputs);
	ews->count = 1;
	ews->activate = activate;
	ews->data = data;
	ews->display_destroy.notify = display_destroy;
	wl_display_add_destroy_listener(display, &ews->display_destroy);
	return ews;
}

void flwm_ews_destroy(struct flwm_ews *ews) {
	if (!ews) return;
	struct ews_client *c, *ctmp;
	wl_list_for_each_safe(c, ctmp, &ews->clients, link) {
		ext_workspace_manager_v1_send_finished(c->manager);
		struct wl_resource *m = c->manager;
		client_destroy(m);
		wl_resource_set_user_data(m, NULL);
		wl_resource_destroy(m);
	}
	struct ews_output *o, *otmp;
	wl_list_for_each_safe(o, otmp, &ews->outputs, link) output_free(o);
	wl_list_remove(&ews->display_destroy.link);
	wl_global_destroy(ews->global);
	free(ews);
}
