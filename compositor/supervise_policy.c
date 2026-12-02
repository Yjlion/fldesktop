/* The decisions of supervise.c, without wlroots (tested in test_supervise) */
#define _POSIX_C_SOURCE 200809L
#include <string.h>
#include <sys/wait.h>

#include "supervise.h"

#define CRASH_WINDOW 60 /* seconds */
#define CRASH_LIMIT 5   /* crashes within CRASH_WINDOW before giving up */

/* the programs worth keeping alive: the first word of the command, without
 * its directory, is one of these */
bool supervise_wanted(const char *cmd) {
	static const char *const names[] = {"fl-panel", "fl-desktop", "fl-launcher"};
	while (*cmd == ' ' || *cmd == '\t') cmd++;
	size_t n = strcspn(cmd, " \t");
	const char *base = cmd;
	for (size_t i = 0; i < n; i++)
		if (cmd[i] == '/') base = cmd + i + 1;
	size_t bn = n - (size_t)(base - cmd);
	for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
		if (strlen(names[i]) == bn && !strncmp(base, names[i], bn)) return true;
	return false;
}

bool supervise_should_restart(int status, bool quitting) {
	if (quitting) return false;
	if (WIFSIGNALED(status)) return true;
	/* 126 and 127: the shell could not run it (not installed): again won't help */
	return WIFEXITED(status) && WEXITSTATUS(status) != 0 && WEXITSTATUS(status) != 126 &&
		WEXITSTATUS(status) != 127;
}

bool supervise_note_crash(long *times, int *ntimes, long now) {
	int k = 0;
	for (int i = 0; i < *ntimes; i++)
		if (now - times[i] < CRASH_WINDOW) times[k++] = times[i];
	if (k == SUPERVISE_MAX_CRASHES) {
		memmove(times, times + 1, (size_t)(k - 1) * sizeof *times);
		k--;
	}
	times[k++] = now;
	*ntimes = k;
	return k < CRASH_LIMIT;
}
