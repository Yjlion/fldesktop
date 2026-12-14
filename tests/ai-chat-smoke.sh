#!/bin/sh
# fl-ai-chat against a fake OpenAI-compatible server (tests/tools/fake-ai.py)
# in a headless session: a message typed and sent comes back as a streamed
# reply (with its thinking split off) and is saved in the chat; a character
# card given on the command line starts a chat with its greeting, and its
# description goes into the system prompt.
# usage: ai-chat-smoke.sh <bindir> [screenshot-dir]
set -u
BIN="$1"
SHOTS="${2:-}"
HERE=$(cd "$(dirname "$0")" && pwd)
for t in python3 grim wtype curl; do
	command -v $t >/dev/null 2>&1 || { echo "no $t"; exit 77; }
done
TMP=$(mktemp -d)
trap 'kill $SRV 2>/dev/null; rm -rf "$TMP"' EXIT
export XDG_RUNTIME_DIR="$TMP/run" HOME="$TMP/home" XDG_CONFIG_HOME="$TMP/home/.config" XDG_DATA_HOME="$TMP/home/.local/share"
mkdir -p "$XDG_RUNTIME_DIR" "$XDG_CONFIG_HOME/fldesktop" && chmod 700 "$XDG_RUNTIME_DIR"
export WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1 WLR_LIBINPUT_NO_DEVICES=1
unset DBUS_SESSION_BUS_ADDRESS
PORT=$((20000 + $$ % 20000))
python3 -I "$HERE/tools/fake-ai.py" $PORT "$TMP/requests.log" &
SRV=$!
sleep 0.5
cat >"$XDG_CONFIG_HOME/fldesktop/ai-chat.ini" <<EOS
[General]
Backend=Mock

[backend:Mock]
Preset=local
Type=openai
URL=http://127.0.0.1:$PORT/v1
Model=mock-model
EOS
CHATS="$XDG_DATA_HOME/fldesktop/ai-chat/chats"

session() { # session <shot name> <fl-ai-chat args...>
	name=$1
	shift
	cat >"$TMP/run.sh" <<EOS
"$BIN/fl-ai-chat" $* &
sleep 2.5
wtype 'Say hello'
wtype -k Return
sleep 3
grim "$TMP/$name.png"
kill \$FLWM_PID
EOS
	timeout 30 "$BIN/fl-wm" -s "sh $TMP/run.sh" >"$TMP/wm.log" 2>&1
	[ -s "$TMP/$name.png" ] || { echo "no screenshot"; tail -20 "$TMP/wm.log"; exit 1; }
	[ -n "$SHOTS" ] && cp "$TMP/$name.png" "$SHOTS/"
}

session ai-chat
grep -q '/chat/completions .*Say hello' "$TMP/requests.log" || { echo "the message was not sent"; cat "$TMP/requests.log"; exit 1; }
python3 -I - "$CHATS" <<'EOP' || exit 1
import glob, json, sys
chats = [json.load(open(f)) for f in glob.glob(sys.argv[1] + "/*.json")]
msgs = [m for c in chats for m in c["messages"]]
if not any(m["role"] == "assistant" and m["text"] == "Hello from the **mock**." and m.get("reasoning") == "Thinking it over."
           for m in msgs):
    print("no saved reply:", json.dumps(chats)[:2000])
    sys.exit(1)
EOP

cat >"$TMP/Ada.json" <<'EOS'
{"spec": "chara_card_v2", "spec_version": "2.0", "data": {"name": "Ada",
 "description": "{{char}} is a lighthouse keeper who talks about ships.",
 "first_mes": "Welcome to the lighthouse, {{user}}.", "personality": "", "scenario": "",
 "mes_example": "", "alternate_greetings": [], "tags": []}}
EOS
: >"$TMP/requests.log"
session ai-chat-character "$TMP/Ada.json"
grep -q 'Ada is a lighthouse keeper' "$TMP/requests.log" || { echo "the card was not in the prompt"; cat "$TMP/requests.log"; exit 1; }
[ -n "$(ls "$XDG_DATA_HOME/fldesktop/ai-chat/characters")" ] || { echo "the card was not added"; exit 1; }
grep -lq 'Welcome to the lighthouse' "$CHATS"/*.json || { echo "no greeting in the chat"; exit 1; }
echo "ai-chat smoke test passed"
