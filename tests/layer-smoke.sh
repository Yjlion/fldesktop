#!/bin/sh
# fl-panel and fl-desktop as wlr-layer-shell surfaces (libfld's fld-layer) in
# a headless fl-wm:
#  - both get a zwlr_layer_surface_v1 and no xdg_toplevel, and draw;
#  - the panel's exclusive zone keeps a maximized window off it;
#  - the panel's menus are popups of its layer surface;
#  - FLD_NO_LAYER_SHELL=1 brings back the ordinary window fl-wm knows by title;
#  - fl-eyes follows the pointer outside its window (fld_pointer_tracker_v1).
# usage: layer-smoke.sh <bindir> <fl-vptr>
set -u
BIN="$1"
VPTR="$2"
for p in fl-wm fl-panel fl-desktop fl-edit fl-eyes; do
	[ -x "$BIN/$p" ] || { echo "no $p, skipping"; exit 77; }
done
command -v wtype >/dev/null 2>&1 || { echo "no wtype, skipping"; exit 77; }
T=$(mktemp -d)
mkdir -p "$T/run" "$T/home/.config/fldesktop" "$T/home/Desktop"
chmod 700 "$T/run"
export XDG_RUNTIME_DIR="$T/run" HOME="$T/home" XDG_CONFIG_HOME="$T/home/.config"
export WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1 WLR_LIBINPUT_NO_DEVICES=1
export PATH="$BIN:$PATH"
# no autostarted panel and desktop: this test starts its own
printf '[autostart]\n1=\n' >"$T/home/.config/fldesktop/wm.ini"
"$BIN/fl-wm" -d >"$T/wm.log" 2>&1 &
WM=$!
PIDS=""
cleanup() {
	for p in $PIDS; do kill "$p" 2>/dev/null; done
	kill $WM 2>/dev/null
	wait 2>/dev/null
	rm -rf "$T"
}
trap cleanup EXIT
fail() {
	echo "FAIL: $*"
	grep -v DEBUG "$T/wm.log" | tail -8
	exit 1
}
for i in $(seq 50); do [ -S "$T/run/wayland-0" ] && break; sleep 0.1; done
export WAYLAND_DISPLAY=wayland-0
geo() { # the frame of the first window whose title matches $1
	rm -f "$T/run/fl-wm-windows"
	kill -USR2 $WM
	for i in $(seq 20); do [ -f "$T/run/fl-wm-windows" ] && break; sleep 0.05; done
	grep -m1 "$1" "$T/run/fl-wm-windows" | cut -d' ' -f1-4
}
wait_for() { # file pattern: up to 5 s
	for i in $(seq 50); do grep -q "$2" "$1" 2>/dev/null && return 0; sleep 0.1; done
	return 1
}

# 1. the panel and desktop as layer surfaces
WAYLAND_DEBUG=1 "$BIN/fl-panel" >/dev/null 2>"$T/panel.log" &
PIDS="$PIDS $!"
WAYLAND_DEBUG=1 "$BIN/fl-desktop" >/dev/null 2>"$T/desktop.log" &
PIDS="$PIDS $!"
wait_for "$T/panel.log" 'zwlr_layer_surface_v1[@#][0-9]*\.configure(' || fail "the panel got no layer configure"
wait_for "$T/desktop.log" 'zwlr_layer_surface_v1[@#][0-9]*\.configure(' || fail "the desktop got no layer configure"
sleep 1
for c in panel desktop; do
	grep -q 'get_layer_surface' "$T/$c.log" || fail "$c: no get_layer_surface"
	grep -q 'xdg_surface[@#][0-9]*\.get_toplevel' "$T/$c.log" && fail "$c: still made an xdg_toplevel"
	# it drew: a buffer attached after the layer surface was acked
	sed -n '/ack_configure/,$p' "$T/$c.log" | grep -q 'wl_surface[@#][0-9]*\.attach(wl_buffer' ||
		fail "$c: nothing drawn after the configure"
done
grep -q 'zwlr_layer_surface_v1[@#][0-9]*\.configure([0-9]*, 1280, 38)' "$T/panel.log" ||
	fail "panel configure: $(grep -m1 'zwlr_layer_surface_v1[@#][0-9]*\.configure' "$T/panel.log")"
grep -q 'zwlr_layer_surface_v1[@#][0-9]*\.configure([0-9]*, 1280, 720)' "$T/desktop.log" ||
	fail "desktop configure: $(grep -m1 'zwlr_layer_surface_v1[@#][0-9]*\.configure' "$T/desktop.log")"
grep -q 'error\|protocol error' "$T/panel.log" && fail "panel: $(grep -m1 error "$T/panel.log")"
grep -q 'map: .*title=fldesktop.panel' "$T/wm.log" && fail "the panel was also mapped as a window"

# 2. the exclusive zone: a maximized window ends above the panel
timeout 60 "$BIN/fl-edit" "$T/note.txt" >/dev/null 2>&1 &
PIDS="$PIDS $!"
for i in $(seq 50); do [ -n "$(geo 'note')" ] && break; sleep 0.1; done
[ -n "$(geo 'note')" ] || fail "no fl-edit window"
wtype -M logo -k Up -m logo
for i in $(seq 30); do
	set -- $(geo 'note')
	[ "$#" = 4 ] && [ $(($2 + $4)) -le 682 ] && [ "$4" -ge 600 ] && break
	sleep 0.1
done
set -- $(geo 'note')
[ "$#" = 4 ] && [ $(($2 + $4)) -le 682 ] && [ "$4" -ge 600 ] || fail "maximized window: $*, expected to end at 682"

# 3. a right click on the panel's empty middle: its menu is a popup of the layer surface
"$VPTR" click 640 701 right
wait_for "$T/panel.log" 'zwlr_layer_surface_v1[@#][0-9]*\.get_popup(xdg_popup' || fail "the panel menu is no layer popup"
wtype -k Escape
sleep 0.3

# 4. the desktop takes the keyboard when it is clicked (on-demand), and key
#    bindings still work then
"$VPTR" click 640 300
sleep 0.3
wait_for "$T/desktop.log" 'wl_keyboard[@#][0-9]*\.enter(' || fail "the desktop never got the keyboard"

# 5. fl-eyes follows the pointer outside its window
WAYLAND_DEBUG=1 "$BIN/fl-eyes" >/dev/null 2>"$T/eyes.log" &
PIDS="$PIDS $!"
wait_for "$T/eyes.log" 'fld_window_manager_v1[@#][0-9]*\.track_pointer(' || fail "fl-eyes did not ask to track the pointer"
sleep 0.5
"$VPTR" move 5 5
"$VPTR" move 1270 600
wait_for "$T/eyes.log" 'fld_pointer_tracker_v1[@#][0-9]*\.motion(' || fail "fl-eyes got no pointer motion"

# 6. without layer-shell: the ordinary window fl-wm knows by title
for p in $PIDS; do kill "$p" 2>/dev/null; done
PIDS=""
sleep 0.5
FLD_NO_LAYER_SHELL=1 "$BIN/fl-panel" >/dev/null 2>&1 &
PIDS="$PIDS $!"
wait_for "$T/wm.log" 'map: .*title=fldesktop.panel' || fail "FLD_NO_LAYER_SHELL: no panel window"

echo "layer smoke test passed"
