#!/bin/sh
# Starts fl-wm headless with fl-edit and checks maximizing from the title bar
# through the window list fl-wm writes on SIGUSR2 (outer frames: x y w h):
#  1. a double click on the title maximizes the window
#  2. a single click on the maximized title leaves it maximized
#  3. a double click on it restores the window where it was
# usage: maximize-smoke.sh <bindir> <fl-vptr>
set -u
BIN="$1"
VPTR="$2"
[ -x "$BIN/fl-wm" ] && [ -x "$BIN/fl-edit" ] || { echo "no fl-wm/fl-edit"; exit 77; }
T=$(mktemp -d)
mkdir -p "$T/run" "$T/config/fldesktop"
chmod 700 "$T/run"
export XDG_RUNTIME_DIR="$T/run" XDG_CONFIG_HOME="$T/config" HOME="$T"
export WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1 WLR_LIBINPUT_NO_DEVICES=1
"$BIN/fl-wm" -n >"$T/wm.log" 2>&1 &
WM=$!
trap 'kill $WM 2>/dev/null; wait $WM 2>/dev/null; rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; grep -v DEBUG "$T/wm.log" | tail -8; exit 1; }
for i in $(seq 50); do [ -S "$T/run/wayland-0" ] && break; sleep 0.1; done
export WAYLAND_DISPLAY=wayland-0
geo() { # the frame of the fl-edit window
	rm -f "$T/run/fl-wm-windows"
	kill -USR2 $WM
	for i in $(seq 20); do [ -f "$T/run/fl-wm-windows" ] && break; sleep 0.05; done
	grep -m1 'fl-edit\|Untitled\|note' "$T/run/fl-wm-windows" | cut -d' ' -f1-4
}
settle() { # waits until the geometry stops changing
	prev=""
	for i in $(seq 30); do
		sleep 0.15
		g=$(geo)
		[ -n "$g" ] && [ "$g" = "$prev" ] && return 0
		prev=$g
	done
}
timeout 30 "$BIN/fl-edit" "$T/note.txt" >/dev/null 2>&1 &
for i in $(seq 50); do [ -n "$(geo)" ] && break; sleep 0.1; done
settle
start=$(geo)
[ -n "$start" ] || fail "no fl-edit window: $(cat "$T/run/fl-wm-windows")"
set -- $start
[ "$3" -lt 1280 ] || fail "the window starts as wide as the screen: $start"
# 1. a double click on the title (12 px below the frame's top), left of the buttons
"$VPTR" dblclick $(($1 + $3 / 3)) $(($2 + 12))
settle
set -- $(geo)
[ "$3" = 1280 ] || fail "a double click did not maximize: $(geo)"
max="$*"
# 2. one click on the maximized title: nothing changes
"$VPTR" click $(($1 + $3 / 3)) $(($2 + 12))
sleep 0.6
settle
[ "$(geo)" = "$max" ] || fail "a click on the maximized title changed it: $(geo), was $max"
# 3. a double click on it: back where it was
"$VPTR" dblclick $(($1 + $3 / 3)) $(($2 + 12))
settle
[ "$(geo)" = "$start" ] || fail "a double click restored to '$(geo)', expected '$start'"
echo "maximize-smoke: ok"
