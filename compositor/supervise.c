/* Keeps the desktop shell running: fl-panel, fl-desktop (and fl-launcher
 * --daemon when it is in [autostart]) are fl-wm's own children, and one that
 * crashes is started again. A program that keeps crashing is given up on. */
#define _POSIX_C_SOURCE 200809L
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wlr/util/log.h>

#include "server.h"
#include "supervise.h"

static pid_t start_child(const char *cmd) {
	pid_t pid = fork();
	if (pid < 0) {
		wlr_log_errno(WLR_ERROR, "fork");
		return -1;
	}
	if (pid == 0) {
		sigset_t set;
		sigemptyset(&set);
		sigprocmask(SIG_SETMASK, &set, NULL);
		signal(SIGCHLD, SIG_DFL);
		signal(SIGPIPE, SIG_DFL);
		setsid();
		/* the shell execs a simple command, so the pid is the program's */
		execl("/bin/sh", "/bin/sh", "-c", cmd, (void *)NULL);
		_exit(127);
	}
	return pid;
}

static void start(struct flwm_supervised *c) {
	c->pid = start_child(c->cmd);
	c->started = time(NULL);
	if (c->pid > 0) wlr_log(WLR_DEBUG, "started %s (pid %d)", c->cmd, (int)c->pid);
}

static int restart_due(void *data) {
	struct flwm_server *server = data;
	if (server->quitting) return 0;
	for (int i = 0; i < server->nsupervised; i++) {
		struct flwm_supervised *c = &server->supervised[i];
		if (c->restart_pending) {
			c->restart_pending = false;
			start(c);
		}
	}
	return 0;
}

void supervise_spawn(struct flwm_server *server, const char *cmd) {
	if (!supervise_wanted(cmd) || server->nsupervised >= FLWM_MAX_AUTOSTART) {
		flwm_spawn(server, cmd);
		return;
	}
	if (!server->supervise_timer)
		server->supervise_timer = wl_event_loop_add_timer(server->event_loop, restart_due, server);
	struct flwm_supervised *c = &server->supervised[server->nsupervised++];
	memset(c, 0, sizeof *c);
	c->cmd = strdup(cmd);
	start(c);
}

void supervise_reap(struct flwm_server *server) {
	for (int i = 0; i < server->nsupervised; i++) {
		struct flwm_supervised *c = &server->supervised[i];
		if (c->pid <= 0) continue;
		int status;
		if (waitpid(c->pid, &status, WNOHANG) != c->pid) continue;
		c->pid = 0;
		if (!supervise_should_restart(status, server->quitting)) continue;
		long now = time(NULL);
		bool quick = now - c->started < 3;
		if (!supervise_note_crash(c->crashes, &c->ncrashes, now)) {
			wlr_log(WLR_ERROR, "%s keeps crashing (status %d); not starting it again", c->cmd, status);
			continue;
		}
		wlr_log(WLR_ERROR, "%s ended (status %d); starting it again", c->cmd, status);
		c->restart_pending = true;
		wl_event_source_timer_update(server->supervise_timer, quick ? 3000 : 1000);
	}
}

void supervise_finish(struct flwm_server *server) {
	if (server->supervise_timer) wl_event_source_remove(server->supervise_timer);
	server->supervise_timer = NULL;
	for (int i = 0; i < server->nsupervised; i++) free(server->supervised[i].cmd);
	server->nsupervised = 0;
}
