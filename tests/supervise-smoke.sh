#!/bin/sh
# Starts fl-wm headless with a stand-in fl-panel in [autostart] and checks
# that fl-wm keeps it running:
#  1. killed (SIGKILL), it is started again
#  2. a clean exit (0) is left alone
#  3. crashing again and again, it is given up on after five times
# usage: supervise-smoke.sh <bindir>
set -u
BIN="$1"
[ -x "$BIN/fl-wm" ] || { echo "no fl-wm"; exit 77; }
T=$(mktemp -d)
mkdir -p "$T/run" "$T/config/fldesktop" "$T/bin"
chmod 700 "$T/run"
export XDG_RUNTIME_DIR="$T/run" XDG_CONFIG_HOME="$T/config" HOME="$T"
export WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1 WLR_LIBINPUT_NO_DEVICES=1
# the stand-in: notes its pid, then waits; "$T/exit" makes the next one quit
cat >"$T/bin/fl-panel" <<EOS
#!/bin/sh
echo \$\$ >>"$T/pids"
if [ -e "$T/exit" ]; then exit 0; fi
while :; do sleep 1; done
EOS
chmod +x "$T/bin/fl-panel"
# by its full path: fl-wm finds its own fl-panel before PATH's
printf '[autostart]\n1=%s/bin/fl-panel\n' "$T" >"$T/config/fldesktop/wm.ini"
"$BIN/fl-wm" >"$T/wm.log" 2>&1 &
WM=$!
trap 'kill $WM 2>/dev/null; wait $WM 2>/dev/null; pkill -f "$T/bin/fl-panel" 2>/dev/null; rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; tail -8 "$T/wm.log"; exit 1; }
starts() { [ -f "$T/pids" ] && wc -l <"$T/pids" || echo 0; }
wait_starts() { # n: waits up to 6 s for the nth start
	for i in $(seq 60); do [ "$(starts)" -ge "$1" ] && return 0; sleep 0.1; done
	fail "expected $1 starts, saw $(starts)"
}
last() { tail -n1 "$T/pids"; }
wait_starts 1
# 1. killed: started again
kill -KILL "$(last)"
wait_starts 2
kill -0 $WM 2>/dev/null || fail "fl-wm ended"
# 3. three more crashes within the minute are started again, the fifth not
for n in 3 4 5; do
	kill -KILL "$(last)"
	wait_starts $n
done
kill -KILL "$(last)"
sleep 4.5
[ "$(starts)" = 5 ] || fail "started again after five quick crashes ($(starts) starts)"
grep -q "keeps crashing" "$T/wm.log" || fail "no log of giving up"
# 2. a clean exit: a fresh fl-wm, whose fl-panel quits at once
kill $WM; wait $WM 2>/dev/null
rm -f "$T/pids"
touch "$T/exit"
"$BIN/fl-wm" >"$T/wm.log" 2>&1 &
WM=$!
wait_starts 1
sleep 2.5
[ "$(starts)" = 1 ] || fail "a clean exit was started again"
echo "supervise-smoke: ok"
