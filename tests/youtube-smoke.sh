#!/bin/sh
# fl-youtube in a headless session, with a fake yt-dlp, curl and media player
# on PATH: words given on the command line are searched for and the results
# shown as a grid of thumbnails; a video's address opens its page, and Enter
# plays it in the media player.
# usage: youtube-smoke.sh <bindir> [screenshot-dir]
set -u
BIN="$1"
SHOTS="${2:-}"
for t in python3 grim wtype; do
	command -v $t >/dev/null 2>&1 || { echo "no $t"; exit 77; }
done
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
export XDG_RUNTIME_DIR="$TMP/run" HOME="$TMP/home" XDG_CONFIG_HOME="$TMP/home/.config"
export XDG_DATA_HOME="$TMP/home/.local/share" XDG_CACHE_HOME="$TMP/home/.cache"
mkdir -p "$XDG_RUNTIME_DIR" "$XDG_CONFIG_HOME/fldesktop" "$TMP/fake" && chmod 700 "$XDG_RUNTIME_DIR"
export WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1 WLR_LIBINPUT_NO_DEVICES=1
unset DBUS_SESSION_BUS_ADDRESS
# the media player's own yt-dlp is not fetched: the one on PATH is used
printf '[Helpers]\nManage=false\n' >"$XDG_CONFIG_HOME/fldesktop/media-player.ini"

# yt-dlp: search results, or one video
cat >"$TMP/fake/yt-dlp" <<EOS
#!/bin/sh
echo "\$*" >>"$TMP/ytdlp.log"
for last; do :; done
case "\$last" in
ytsearch*) python3 -I "$TMP/fake/results.py" ;;
*watch*) echo '{"id":"vid00000001","title":"How lighthouses work","channel":"Coast Channel","channel_id":"UCabcdefghijklmnopqrstuv","duration":754,"view_count":48213,"upload_date":"20261201","description":"Lenses, lamps and the people who kept them."}' ;;
*) exit 1 ;;
esac
EOS
cat >"$TMP/fake/results.py" <<'EOS'
import json
titles = ["How lighthouses work", "Ten famous lighthouses", "A night at the lighthouse",
          "Building a lens by hand", "Storm at sea, 4 hours", "Lighthouse keepers remember",
          "Fog horns explained", "The tallest lighthouse", "Live: harbour camera"]
entries = []
for i, t in enumerate(titles):
    entries.append({"_type": "url", "ie_key": "Youtube", "id": "vid%08d" % (i + 1), "title": t,
                    "channel": ["Coast Channel", "Sea Stories", "Maps & More"][i % 3],
                    "channel_id": "UCabcdefghijklmnopqrstuv", "duration": [754, 1302, 3725, 488][i % 4],
                    "view_count": [48213, 1200000, 987, 35000][i % 4], "timestamp": 1797000000 - i * 300000,
                    "live_status": "is_live" if t.startswith("Live") else None})
print(json.dumps({"_type": "playlist", "title": "lighthouse", "entries": entries}))
EOS
# curl: a thumbnail (a PNG, whatever the name), coloured by its address
cat >"$TMP/fake/curl" <<'EOS'
#!/usr/bin/env python3
import sys, zlib, struct, hashlib
args = sys.argv[1:]
out = args[args.index("-o") + 1]
h = hashlib.md5(args[-1].encode()).digest()
w, hgt = 320, 180
rows = b""
for y in range(hgt):
    row = bytearray([0])
    for x in range(w):
        row += bytes([(h[0] + x // 2) % 256, (h[1] + y) % 256, (h[2] + (x + y) // 3) % 256])
    rows += bytes(row)
def chunk(t, d):
    return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, hgt, 8, 2, 0, 0, 0)) + \
      chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")
open(out, "wb").write(png)
EOS
cat >"$TMP/fake/fl-media-player" <<EOS
#!/bin/sh
echo "\$*" >>"$TMP/player.log"
EOS
chmod +x "$TMP/fake/yt-dlp" "$TMP/fake/curl" "$TMP/fake/fl-media-player"
export PATH="$TMP/fake:$PATH"

session() { # session <shot name> <keys> <fl-youtube args...>
	name=$1
	keys=$2
	shift 2
	# (fl-wm puts its own folder first on PATH: the fakes go before it again)
	cat >"$TMP/run.sh" <<EOS
export PATH="$TMP/fake:\$PATH"
"$BIN/fl-youtube" $* &
sleep 3
$keys
grim "$TMP/$name.png"
kill \$FLWM_PID
EOS
	timeout 30 "$BIN/fl-wm" -s "sh $TMP/run.sh" >"$TMP/wm.log" 2>&1
	[ -s "$TMP/$name.png" ] || { echo "no screenshot"; tail -20 "$TMP/wm.log"; exit 1; }
	[ -n "$SHOTS" ] && cp "$TMP/$name.png" "$SHOTS/"
}

session youtube ":" lighthouse
grep -q -- '-- ytsearch30:lighthouse$' "$TMP/ytdlp.log" || { echo "no search"; cat "$TMP/ytdlp.log"; exit 1; }
n=$(ls "$XDG_CACHE_HOME/fldesktop/youtube/thumbs" 2>/dev/null | wc -l)
[ "$n" -ge 9 ] || { echo "thumbnails: $n"; exit 1; }

session youtube-video "wtype -k Return; sleep 1" "https://www.youtube.com/watch?v=vid00000001"
grep -q -- '--skip-download .*-- https://www.youtube.com/watch?v=vid00000001$' "$TMP/ytdlp.log" ||
	{ echo "the video was not looked up"; cat "$TMP/ytdlp.log"; exit 1; }
grep -qx -- '-- https://www.youtube.com/watch?v=vid00000001' "$TMP/player.log" 2>/dev/null ||
	{ echo "not played"; cat "$TMP/player.log" 2>/dev/null; exit 1; }
grep -q vid00000001 "$XDG_DATA_HOME/fldesktop/youtube/history.json" || { echo "not in the history"; exit 1; }
echo "youtube smoke test passed"
