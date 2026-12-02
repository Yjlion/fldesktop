/* Restarting the desktop shell's programs when they crash (supervise.c) */
#ifndef FLWM_SUPERVISE_H
#define FLWM_SUPERVISE_H

#include <stdbool.h>

#define SUPERVISE_MAX_CRASHES 8

struct flwm_server;

/* Starts cmd. fl-panel, fl-desktop and fl-launcher stay our children and are
 * started again when they crash; anything else is run as flwm_spawn does. */
void supervise_spawn(struct flwm_server *server, const char *cmd);
/* On SIGCHLD: collect the children that ended and plan their restart */
void supervise_reap(struct flwm_server *server);
void supervise_finish(struct flwm_server *server);

/* the pure parts, for the tests */
bool supervise_wanted(const char *cmd);
/* a crash (a signal or a failure exit, but not "command not found"), and
 * not while fl-wm quits */
bool supervise_should_restart(int status, bool quitting);
/* records a crash at now; false once there were too many within a minute */
bool supervise_note_crash(long *times, int *ntimes, long now);

#endif
