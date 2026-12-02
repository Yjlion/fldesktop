// fl-wm: which shell programs are restarted, and when to give up
extern "C" {
#include "supervise.h"
}
#include <sys/wait.h>
#include "test.h"

static int exited(int code) { return (code & 0xff) << 8; }
static int killed(int sig) { return sig & 0x7f; }

int main() {
  CHECK(supervise_wanted("fl-panel"));
  CHECK(supervise_wanted("fl-desktop"));
  CHECK(supervise_wanted("  /usr/bin/fl-launcher --daemon"));
  CHECK(!supervise_wanted("fl-autostart"));
  CHECK(!supervise_wanted("fl-panelx"));
  CHECK(!supervise_wanted("my-fl-panel"));
  CHECK(!supervise_wanted("swaybg -i x.png"));
  CHECK(!supervise_wanted(""));

  CHECK(WIFSIGNALED(killed(9)));
  CHECK(supervise_should_restart(killed(9), false));
  CHECK(supervise_should_restart(killed(11), false));
  CHECK(supervise_should_restart(exited(1), false));
  CHECK(!supervise_should_restart(exited(0), false)); // closed on purpose
  CHECK(!supervise_should_restart(exited(127), false)); // not installed
  CHECK(!supervise_should_restart(killed(9), true));  // fl-wm is quitting

  long times[SUPERVISE_MAX_CRASHES];
  int n = 0;
  for (int i = 0; i < 4; i++) CHECK(supervise_note_crash(times, &n, 1000 + i));
  CHECK(!supervise_note_crash(times, &n, 1004)); // the fifth within a minute
  CHECK(supervise_note_crash(times, &n, 1100));  // the old ones have expired
  CHECK_EQ(n, 1);
  // many spread out crashes never fill the record
  n = 0;
  for (int i = 0; i < 50; i++) CHECK(supervise_note_crash(times, &n, i * 30));
  CHECK(n <= SUPERVISE_MAX_CRASHES);
  return test_result("supervise");
}
