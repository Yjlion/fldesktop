#!/bin/sh
# Regenerates screenshots/*.png from a headless session (needs grim and wtype).
#   tools/screenshots.sh [builddir]
#   FLD_SHOTS=desktop,youtube tools/screenshots.sh [builddir]   only these
# Runs on a private D-Bus session bus (notifications, portal). The screenshots
# of printers, bluetooth, packages, flatpak and firewall need those services;
# they are taken in the test containers (tests/container).
set -eu
if [ -z "${FLD_SHOT_BUS:-}" ] && command -v dbus-run-session >/dev/null 2>&1; then
	FLD_SHOT_BUS=1 exec dbus-run-session -- "$0" "$@"
fi
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${1:-$ROOT/build}
OUT="$ROOT/screenshots"
TMP=$(mktemp -d)
trap 'kill $WM 2>/dev/null; rm -rf "$TMP"' EXIT
mkdir -p "$OUT" "$TMP/run" "$TMP/home/Desktop/Projects" "$TMP/home/Documents" "$TMP/home/Pictures" \
         "$TMP/home/Downloads" "$TMP/home/Music" "$TMP/home/.config/fldesktop"
chmod 700 "$TMP/run"
cp "$ROOT/README.md" "$TMP/home/Desktop/README.md"
cp "$ROOT/apps/fl-calc/calc_engine.cpp" "$TMP/home/Documents/"
cp -r "$ROOT/apps" "$TMP/home/Documents/fldesktop-apps"
cp "$ROOT/data/backgrounds/default.svg" "$TMP/home/Pictures/wallpaper.svg"
for i in "$ROOT"/data/icons/hicolor/scalable/apps/*.svg; do cp "$i" "$TMP/home/Pictures/"; done
# fl-mixer talks to the PipeWire of the user running this script
PW_RUN=${XDG_RUNTIME_DIR:-/run/user/$(id -u)}
export PIPEWIRE_RUNTIME_DIR="$PW_RUN" HOME="$TMP/home" XDG_RUNTIME_DIR="$TMP/run" XDG_CONFIG_HOME="$TMP/home/.config"
export XDG_DATA_DIRS="$BUILD/share:/usr/share" FLD_DATADIR="$BUILD/share/fldesktop" PATH="$BUILD/bin:$PATH"
export WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1 WLR_LIBINPUT_NO_DEVICES=1
LOG="$TMP/wm.log"

# FLD_SHOTS: a comma list of the screenshots to take (all when empty)
want() {
	[ -z "${FLD_SHOTS:-}" ] && return 0
	case ",$FLD_SHOTS," in *",$1,"*) return 0 ;; esac
	return 1
}

session() { # session <startup> <wait> <name> [keys...]
	want "$NAME" || return 0
	"$BUILD/bin/fl-wm" -s "$1" >"$LOG" 2>&1 &
	WM=$!
	sleep "$2"
	export WAYLAND_DISPLAY=$(grep -ao 'WAYLAND_DISPLAY=[a-z0-9-]*' "$LOG" | head -1 | cut -d= -f2)
	shift 3 || true
	grim "$OUT/$NAME.png"
	kill $WM; wait $WM 2>/dev/null || true
}

NAME=desktop; session "fl-desktop & fl-panel & sleep 1.5; fl-term -d $HOME/Documents & sleep 0.6; fl-files $HOME" 5 x
NAME=terminal; session "fl-panel & fl-term -e sh -c 'ls --color=always /usr/share | head -12; printf \"\\033[1;32mfl-term\\033[0m: \\033[38;5;208m256\\033[0m and \\033[38;2;100;180;255mtrue colour\\033[0m, UTF-8 ✓ ─│┌┐\\n\"; exec sh'" 3.5 x
NAME=editor; session "fl-panel & fl-edit $HOME/Documents/calc_engine.cpp $HOME/Desktop/README.md" 3.5 x
NAME=files; session "fl-panel & fl-files $HOME/Pictures" 4 x
NAME=calculator; session "fl-panel & fl-calc" 3 x
NAME=viewer; session "fl-panel & fl-view $HOME/Pictures/wallpaper.svg" 3.5 x
NAME=greeter; session "fl-greet --demo" 3 x
NAME=settings; session "fl-panel & fl-settings appearance" 3.5 x
# merged pages: Input (its Mouse & Touchpad tab), Displays (its Night Light tab)
NAME=settings-input; session "fl-panel & fl-settings mouse" 3.5 x
NAME=settings-displays; session "fl-panel & fl-settings nightlight" 3.5 x
NAME=keyboard; session "fl-panel & fl-edit $HOME/Desktop/README.md & sleep 1.2; fl-osk" 4 x
NAME=charmap; session "fl-panel & fl-charmap" 4 x
NAME=notifications; session "fl-notifyd & fl-panel & sleep 1.5; $ROOT/tools/demo-notifications.sh" 4 x
# the file chooser of xdg-desktop-portal-fl, called the way xdg-desktop-portal does
DOCS=$(printf '%s' "$HOME/Documents" | od -An -v -tx1 | tr -s ' \n' ' ' | sed 's/ \([0-9a-f][0-9a-f]\)/0x\1, /g')
NAME=filechooser; session "fl-panel & xdg-desktop-portal-fl & sleep 1.5; gdbus call --session \
	-d org.freedesktop.impl.portal.desktop.fl -o /org/freedesktop/portal/desktop \
	-m org.freedesktop.impl.portal.FileChooser.OpenFile /org/freedesktop/portal/desktop/request/1_1/s1 \
	org.example.App '' 'Open a Document' \"{'current_folder': <@ay [$DOCS 0x00]>, 'filters': <[('Text', [(uint32 0, '*.txt')]), ('All files', [(uint32 0, '*')])]>}\" &" 4 x
if [ -S "$PW_RUN/pipewire-0" ]; then
	"$BUILD/tests/fl-tone" 15 "Music Player" >/dev/null 2>&1 &
	NAME=mixer; session "fl-panel & fl-mixer" 4 x
else
	echo "no PipeWire at $PW_RUN: skipping the mixer screenshot" >&2
fi
NAME=taskmgr; session "fl-panel & fl-taskmgr" 4 x
NAME=taskmgr-performance; session "fl-panel & fl-taskmgr --performance" 9 x
# keys typed with wtype from inside the session
NAME=files-search; session "fl-panel & fl-files $HOME/Documents/fldesktop-apps & sleep 1.5; wtype -M ctrl -M shift f -m shift -m ctrl; sleep 0.4; wtype '*.h'; wtype -k Return; sleep 0.8; wtype -M ctrl 3 -m ctrl" 4.5 x
printf '[Appearance]\nScheme=fld-rounded\n' > "$HOME/.config/fldesktop/desktop.ini"
NAME=styles; session "fl-panel & fl-settings appearance" 3.5 x
rm -f "$HOME/.config/fldesktop/desktop.ini"
if want video && command -v ffmpeg >/dev/null 2>&1 && [ -x "$BUILD/bin/fl-media-player" ]; then
	ffmpeg -loglevel error -y -f lavfi -i testsrc2=duration=20:size=1280x720:rate=30 -f lavfi -i sine=frequency=440:duration=20 \
		-c:v libx264 -pix_fmt yuv420p -c:a aac -shortest "$HOME/clip.mkv"
	printf '1\n00:00:00,500 --> 00:00:19,000\nHello from fl-media-player subtitles\n' > "$HOME/clip.srt"
	NAME=video; session "fl-panel & fl-media-player $HOME/clip.mkv" 6 x
else
	echo "no ffmpeg or fl-media-player: skipping the video screenshot" >&2
fi
# GTK menus in the accent: a GTK 3 window with its File menu open (gtk.css
# written by fl-autostart, without the system's autostart programs)
if pkg-config --exists gtk+-3.0 && cc "$ROOT/tools/gtk-menu-demo.c" -o "$TMP/gtk-menu-demo" \
	$(pkg-config --cflags --libs gtk+-3.0) 2>/dev/null; then
	printf '[Appearance]\nAccent=#9141ac\n' > "$HOME/.config/fldesktop/desktop.ini"
	mkdir -p "$TMP/no-xdg"
	XDG_CONFIG_DIRS="$TMP/no-xdg" "$BUILD/bin/fl-autostart" >/dev/null 2>&1 || true
	NAME=gtk-menus; session "fl-panel & GDK_BACKEND=wayland $TMP/gtk-menu-demo & sleep 2; wtype -k F10" 4 x
	rm -f "$HOME/.config/fldesktop/desktop.ini"
else
	echo "no GTK 3 development files: skipping the GTK menu screenshot" >&2
fi
# the optional browsers, when built (cmake -DFLD_BUILD_DILLO=ON -DFLD_BUILD_NETSURF=ON,
# FLD_EXTRAS_BUILD: that build tree), on a page served from here
EXTRAS=${FLD_EXTRAS_BUILD:-$ROOT/build-extras}
if [ -x "$EXTRAS/bin/fl-dillo" ] || [ -x "$EXTRAS/bin/fl-netsurf" ]; then
	mkdir -p "$TMP/www"
	cat > "$TMP/www/index.html" <<'HTML'
<!doctype html><html><head><title>fldesktop</title></head><body>
<h1>fldesktop</h1><p>A lightweight Wayland desktop built with <a href="https://www.fltk.org/">FLTK</a>:
a compositor, a panel, a launcher and a set of applications.</p>
<h2>Browsers</h2><ul><li><b>fl-web</b>: WPE WebKit</li><li><b>fl-dillo</b>: Dillo, rebuilt with FLTK 1.4</li>
<li><b>fl-netsurf</b>: NetSurf's engine with an FLTK front end</li></ul>
<form><input name="q" value="Search"> <input type="submit" value="Go"></form></body></html>
HTML
	(cd "$TMP/www" && exec python3 -m http.server 8765 --bind 127.0.0.1 >/dev/null 2>&1) &
	HTTP=$!
	sleep 1
	if [ -x "$EXTRAS/bin/fl-dillo" ]; then
		DILLO_DIR=$(dirname "$(find "$EXTRAS/extras" -path '*/src/dillo' -type f | head -1)")
		NAME=dillo; session "fl-panel & PATH=$DILLO_DIR:\$PATH $EXTRAS/bin/fl-dillo http://127.0.0.1:8765/" 4 x
	fi
	if [ -x "$EXTRAS/bin/fl-netsurf" ]; then
		NS_RES=$(find "$EXTRAS/extras" -path '*/frontends/gtk/res' -type d | head -1)
		NAME=netsurf; session "fl-panel & FLD_NETSURF_RESOURCES=$NS_RES $EXTRAS/bin/fl-netsurf http://127.0.0.1:8765/" 5 x
	fi
	kill $HTTP 2>/dev/null || true
fi
# tabs, the menu bar and a selection; then the other settings again (the menu bar is off by default)
NAME=files-tabs; session "fl-panel & fl-files $HOME/Pictures & sleep 1.5; wtype -M ctrl t -m ctrl; sleep 0.4; \
	wtype -M ctrl l -m ctrl; wtype '$HOME/Documents'; wtype -k Return; sleep 0.4; wtype -M ctrl t -m ctrl; sleep 0.4; \
	wtype -M alt 1 -m alt; sleep 0.3; wtype -M ctrl m -m ctrl; sleep 0.3; wtype -M ctrl a -m ctrl" 5.5 x
rm -f "$HOME/.config/fldesktop/files.ini"
NAME=files-connect; session "fl-panel & fl-files --connect" 4 x
# not the overview page: it shows the computer's name
NAME=sysinfo-devices; session "fl-panel & fl-sysinfo --page devices" 3.5 x
# gradient <width> <height> <#top-left> <#bottom-right> <file.png> [text-free]: a
# picture made without image tools (placeholder thumbnails and avatars)
gradient() {
	python3 -I - "$@" <<'EOP'
import struct, sys, zlib
w, h = int(sys.argv[1]), int(sys.argv[2])
a = [int(sys.argv[3][i:i + 2], 16) for i in (1, 3, 5)]
b = [int(sys.argv[4][i:i + 2], 16) for i in (1, 3, 5)]
rows = bytearray()
for y in range(h):
    rows.append(0)
    for x in range(w):
        t = (x / w + y / h) / 2
        rows += bytes(round(a[k] + (b[k] - a[k]) * t) for k in range(3))
def chunk(t, d):
    return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
open(sys.argv[5], "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                              + chunk(b"IDAT", zlib.compress(bytes(rows))) + chunk(b"IEND", b""))
EOP
}

# fl-youtube (optional package), with a fake yt-dlp and thumbnails made here:
# no network
if want youtube && [ -x "$BUILD/bin/fl-youtube" ]; then
	FAKE="$TMP/fake"
	mkdir -p "$FAKE" "$TMP/thumbs"
	printf '[Helpers]\nManage=false\n' > "$HOME/.config/fldesktop/media-player.ini"
	set -- "#2a5d9f #f2b880" "#1f6f5c #c8e6a0" "#4b2c6f #e88d72" "#0f3d5e #7fd1e8" "#5c3a1e #f5d76e" \
		"#203a43 #8fb9a8" "#6d214f #f7b267" "#1b4332 #b7e4c7" "#3d2c8d #c3a6ff"
	i=1
	for pair in "$@"; do
		gradient 320 180 ${pair% *} ${pair#* } "$TMP/thumbs/vid0000000$i.png"
		i=$((i + 1))
	done
	cat > "$FAKE/yt-dlp" <<'EOS'
#!/bin/sh
for last; do :; done
case "$last" in
ytsearch*) exec python3 -I -c '
import json, time
titles = ["How lighthouses work", "Ten famous lighthouses", "A night at the lighthouse",
          "Building a lens by hand", "Storm at sea, 4 hours", "Lighthouse keepers remember",
          "Fog horns explained", "The tallest lighthouse", "Live: harbour camera"]
ch = ["Coast Channel", "Sea Stories", "Maps & More"]
now = int(time.time())
print(json.dumps({"_type": "playlist", "title": "lighthouse", "entries": [
    {"_type": "url", "ie_key": "Youtube", "id": "vid%08d" % (i + 1), "title": t, "channel": ch[i % 3],
     "duration": [754, 1302, 3725, 488][i % 4], "view_count": [48213, 1200000, 987, 35000][i % 4],
     "timestamp": now - 7200 - i * 260000, "live_status": "is_live" if t.startswith("Live") else None}
    for i, t in enumerate(titles)]}))' ;;
*) exit 1 ;;
esac
EOS
	cat > "$FAKE/curl" <<EOS
#!/bin/sh
out=; for a; do [ "\$prev" = -o ] && out=\$a; prev=\$a; done
for last; do :; done
id=\$(echo "\$last" | sed 's|.*/vi/\([^/]*\)/.*|\1|')
cp "$TMP/thumbs/\$id.png" "\$out"
EOS
	chmod +x "$FAKE/yt-dlp" "$FAKE/curl"
	NAME=youtube; session "fl-panel & PATH=$FAKE:\$PATH fl-youtube lighthouse" 5 x
	rm -f "$HOME/.config/fldesktop/media-player.ini"
fi

# fl-ai-chat (optional package): a character chat (role-play) and a chat with
# a picture and Markdown, written as saved chats; nothing is sent anywhere
if [ -x "$BUILD/bin/fl-ai-chat" ] && { want ai-chat || want ai-chat-picture; }; then
	AI="$HOME/.local/share/fldesktop/ai-chat"
	mkdir -p "$AI/chats" "$AI/media/c1" "$AI/characters"
	printf '[General]\nBackend=Local\n[Persona]\nName=Sam\n[backend:Local]\nPreset=local\nType=openai\nURL=http://127.0.0.1:9/v1\nModel=local-model\n' \
		> "$HOME/.config/fldesktop/ai-chat.ini"
	gradient 400 600 "#2b5876" "#f4a261" "$TMP/ada.png"
	python3 -I - "$TMP/ada.png" "$AI/characters/Ada.png" <<'EOP'
import base64, json, struct, sys, zlib
png = open(sys.argv[1], "rb").read()
card = {"spec": "chara_card_v2", "spec_version": "2.0", "data": {"name": "Ada",
        "description": "{{char}} keeps the lighthouse on a stormy coast.", "first_mes": "Welcome to the lighthouse.",
        "creator_notes": "A lighthouse keeper who talks about ships, storms and the sea.", "personality": "",
        "scenario": "", "mes_example": "", "alternate_greetings": [], "tags": []}}
data = b"chara\x00" + base64.b64encode(json.dumps(card).encode())
chunk = struct.pack(">I", len(data)) + b"tEXt" + data + struct.pack(">I", zlib.crc32(b"tEXt" + data) & 0xffffffff)
i = png.rfind(b"IEND") - 4
open(sys.argv[2], "wb").write(png[:i] + chunk + png[i:])
EOP
	cat > "$AI/chats/c2.json" <<'EOS'
{"format":1,"id":"c2","title":"Ada","backend":"Local","model":"","media_model":"","mode":"chat","character":"Ada.png","system":"","created":1765700000,"updated":1765720000,"params":{},
"messages":[
{"role":"assistant","name":"Ada","text":"*The lamp swings overhead as she turns.* \"Welcome to the lighthouse, Sam. Mind the steps, they're slick tonight.\"","time":1765710000},
{"role":"user","name":"Sam","text":"*shakes off the rain* \"Thanks. Seen any ships out there?\"","time":1765710100},
{"role":"assistant","name":"Ada","text":"*She taps the logbook.* \"Three since dusk. The **Mary Rose** was the last; her captain never signals.\"\n\n*A gust rattles the windows.* \"Tea? It'll be a long night.\"","time":1765710200}
]}
EOS
	NAME=ai-chat; session "fl-panel & fl-ai-chat" 4 x
	gradient 512 288 "#3a6ea5" "#f0c27b" "$AI/media/c1/lighthouse-at-dusk.png"
	cat > "$AI/chats/c1.json" <<EOS
{"format":1,"id":"c1","title":"A lighthouse at dusk","backend":"Local","model":"","media_model":"","mode":"chat","character":"","system":"","created":1765700000,"updated":1765730000,"params":{},
"messages":[
{"role":"user","text":"A lighthouse at dusk, soft colours","time":1765710000},
{"role":"assistant","text":"Here it is: **a lighthouse at dusk**, in *soft colours*.","time":1765710050,"files":[{"path":"$AI/media/c1/lighthouse-at-dusk.png","name":"lighthouse-at-dusk.png","mime":"image/png"}]}
]}
EOS
	NAME=ai-chat-picture; session "fl-panel & fl-ai-chat" 4 x
	rm -rf "$AI" "$HOME/.config/fldesktop/ai-chat.ini"
fi

# the launcher needs a key press (Super+Space) from wtype
if want launcher; then
"$BUILD/bin/fl-wm" -s "fl-desktop & fl-panel" >"$LOG" 2>&1 &
WM=$!
sleep 2.5
export WAYLAND_DISPLAY=$(grep -ao 'WAYLAND_DISPLAY=[a-z0-9-]*' "$LOG" | head -1 | cut -d= -f2)
wtype -M logo ' ' -m logo
sleep 3
grim "$OUT/launcher.png"
kill $WM; wait $WM 2>/dev/null || true
fi
ls -1 "$OUT"
