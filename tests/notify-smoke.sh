#!/bin/sh
# Starts fl-wm headless with a notification server on a private session bus,
# sends notifications over D-Bus and checks the server's answers, the history
# and the NotificationClosed signal.
# server fl-notifyd: the program of its own
# server fl-panel: the panel serves notifications; it takes the name from an
# fl-notifyd that runs already, and the history outlives a restart of it
# usage: notify-smoke.sh <bindir> [fl-notifyd|fl-panel]
set -u
BIN="$1"
SERVER="${2:-fl-notifyd}"
command -v dbus-run-session >/dev/null 2>&1 || { echo "no dbus-run-session"; exit 77; }
command -v gdbus >/dev/null 2>&1 || { echo "no gdbus"; exit 77; }
[ -x "$BIN/fl-notifyd" ] || { echo "no fl-notifyd"; exit 77; }
[ -x "$BIN/$SERVER" ] || { echo "no $SERVER"; exit 77; }
if [ -z "${FLD_IN_BUS:-}" ]; then
	# a bus of our own with no services to start: with fldesktop (or another
	# notification server) installed, the first call would otherwise start
	# that one, which would own the name before the fl-notifyd under test
	B=$(mktemp -d)
	mkdir -p "$B/services"
	cat >"$B/bus.conf" <<CONF
<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <type>session</type>
  <listen>unix:dir=$B</listen>
  <servicedir>$B/services</servicedir>
  <policy context="default">
    <allow send_destination="*" eavesdrop="true"/>
    <allow eavesdrop="true"/>
    <allow own="*"/>
  </policy>
</busconfig>
CONF
	FLD_IN_BUS=1 dbus-run-session --config-file="$B/bus.conf" -- "$0" "$@"
	status=$?
	rm -rf "$B"
	exit $status
fi
T=$(mktemp -d)
mkdir -p "$T/run" "$T/config"
chmod 700 "$T/run"
export XDG_RUNTIME_DIR="$T/run" XDG_CONFIG_HOME="$T/config"
export WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1 WLR_LIBINPUT_NO_DEVICES=1
if [ "$SERVER" = fl-panel ]; then
	# fl-notifyd first (as D-Bus would start it), then the panel takes over
	START="$BIN/fl-notifyd & sleep 1.5; exec $BIN/fl-panel"
else
	START="$BIN/fl-notifyd"
fi
"$BIN/fl-wm" -d -s "$START" >"$T/wm.log" 2>&1 &
WM=$!
trap 'kill $WM 2>/dev/null; wait $WM 2>/dev/null; rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; tail -30 "$T/wm.log"; exit 1; }
# the pids of a program of this test's session (its XDG_RUNTIME_DIR): other
# tests may run the same programs at the same time
pids_of() {
	for p in /proc/[0-9]*; do
		[ "$(cat "$p/comm" 2>/dev/null)" = "$1" ] || continue
		{ tr '\0' '\n' <"$p/environ"; } 2>/dev/null | grep -qx "XDG_RUNTIME_DIR=$T/run" && echo "${p#/proc/}"
	done
}
call() { gdbus call --session -d org.freedesktop.Notifications -o /org/freedesktop/Notifications -m "$@"; }
for i in $(seq 1 50); do
	call org.freedesktop.Notifications.GetServerInformation >/dev/null 2>&1 && break
	sleep 0.1
done
if [ "$SERVER" = fl-panel ]; then
	for i in $(seq 1 50); do
		[ -z "$(pids_of fl-notifyd)" ] && break
		sleep 0.1
	done
	[ -n "$(pids_of fl-notifyd)" ] && fail "fl-notifyd still runs: the panel did not take the name"
	[ -n "$(pids_of fl-panel)" ] || fail "fl-panel does not run"
fi
info=$(call org.freedesktop.Notifications.GetServerInformation) || fail "no server"
echo "$info" | grep -q "'fl-notifyd', 'fldesktop'" || fail "server information: $info"
caps=$(call org.freedesktop.Notifications.GetCapabilities)
echo "$caps" | grep -q "'actions'" || fail "capabilities: $caps"
gdbus monitor --session -d org.freedesktop.Notifications >"$T/signals" 2>&1 &
MON=$!
sleep 0.3
id=$(call org.freedesktop.Notifications.Notify test 0 dialog-information "Hello" "<b>World</b>" '["default","Open"]' '{}' 0 |
	sed -n 's/.*uint32 \([0-9]*\).*/\1/p')
[ -n "$id" ] && [ "$id" -gt 0 ] || fail "Notify returned '$id'"
id2=$(call org.freedesktop.Notifications.Notify test "$id" "" "Hello again" "" '[]' '{}' 0 | sed -n 's/.*uint32 \([0-9]*\).*/\1/p')
[ "$id2" = "$id" ] || fail "replaces_id gave $id2, wanted $id"
sleep 1
grep -q "map: .*fldesktop.notification" "$T/wm.log" || fail "popup window was not mapped"
hist=$(call org.fldesktop.Notifications.GetHistory)
echo "$hist" | grep -q "'Hello again'" || fail "history: $hist"
call org.freedesktop.Notifications.CloseNotification "$id" >/dev/null || fail "CloseNotification"
sleep 0.5
kill $MON 2>/dev/null
grep -q "NotificationClosed (uint32 $id, uint32 3)" "$T/signals" || { cat "$T/signals"; fail "no NotificationClosed signal"; }
if [ "$SERVER" = fl-panel ]; then
	# the panel restarted reads the history it wrote
	[ -s "$T/run/fldesktop/notify-history.json" ] || fail "no history file"
	kill -TERM $(pids_of fl-panel)
	for i in $(seq 1 50); do [ -z "$(pids_of fl-panel)" ] && break; sleep 0.1; done
	SOCK=$(grep -o 'WAYLAND_DISPLAY=[a-z0-9-]*' "$T/wm.log" | head -1 | cut -d= -f2)
	[ -n "$SOCK" ] || fail "no WAYLAND_DISPLAY in the log"
	WAYLAND_DISPLAY="$SOCK" "$BIN/fl-panel" >>"$T/wm.log" 2>&1 &
	PANEL=$!
	trap 'kill $PANEL $WM 2>/dev/null; wait $WM 2>/dev/null; rm -rf "$T"' EXIT
	sleep 0.5
	for i in $(seq 1 80); do
		call org.fldesktop.Notifications.GetHistory >/dev/null 2>&1 && break
		sleep 0.1
	done
	call org.fldesktop.Notifications.GetHistory | grep -q "'Hello again'" || fail "the history was lost in the restart"
	# new ids go on from the ones in the history
	id3=$(call org.freedesktop.Notifications.Notify test 0 "" "After" "" '[]' '{}' 0 | sed -n 's/.*uint32 \([0-9]*\).*/\1/p')
	[ -n "$id3" ] && [ "$id3" -gt "$id" ] || fail "the id after the restart is '$id3', not above $id"
fi
call org.fldesktop.Notifications.SetDoNotDisturb true >/dev/null
call org.fldesktop.Notifications.GetHistory | grep -q "], true)" || fail "do not disturb not set"
grep -q "DoNotDisturb=true" "$T/config/fldesktop/notifications.ini" 2>/dev/null || fail "do not disturb not saved"
call org.fldesktop.Notifications.Clear >/dev/null
call org.fldesktop.Notifications.GetHistory | grep -q "(@a(ussssx) \[\]" || fail "history not cleared"
echo "notification smoke test passed ($SERVER)"
exit 0
