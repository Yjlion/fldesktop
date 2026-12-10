#!/usr/bin/env python3
"""Drives the VM that tools/qemu-run.sh starts. Run it inside that container.

  qemu-ctl.py shot FILE.png             a screenshot
  qemu-ctl.py strip PREFIX COUNT SECS   COUNT screenshots, SECS apart, PREFIX-NNN.png
  qemu-ctl.py key COMBO...              keys, e.g. ctrl-alt-l ret esc
  qemu-ctl.py type TEXT                 types TEXT (\\n is Return)
  qemu-ctl.py sh COMMAND [TIMEOUT]      runs COMMAND in the root shell on the serial port
  qemu-ctl.py hmp COMMAND               a QEMU monitor command
  qemu-ctl.py wait-change SECS          waits until the screen stops changing
"""
import hashlib
import os
import re
import socket
import sys
import time
import uuid

MON = "/run/qemu-mon.sock"
SERIAL = "/run/qemu-serial.sock"


def hmp(cmd):
    s = socket.socket(socket.AF_UNIX)
    s.connect(MON)
    s.settimeout(30)
    buf = b""
    while not buf.endswith(b"(qemu) "):
        buf += s.recv(4096)
    s.sendall(cmd.encode() + b"\n")
    buf = b""
    while not buf.endswith(b"(qemu) "):
        buf += s.recv(4096)
    s.close()
    # strip the echoed command and the prompt (the monitor echoes with escapes)
    text = re.sub(rb"\x1b\[[0-9;]*[A-Za-z]", b"", buf).decode(errors="replace")
    lines = text.replace("\r", "").split("\n")
    return "\n".join(lines[1:-1]).strip()


def shot(path):
    tmp = path + ".ppm"
    out = hmp(f"screendump {tmp}")
    if out:
        print(out, file=sys.stderr)
    os.system(f"convert {tmp} {path} && rm -f {tmp}")


def digest():
    tmp = "/tmp/qemu-ctl-digest.ppm"
    hmp(f"screendump {tmp}")
    with open(tmp, "rb") as f:
        return hashlib.sha1(f.read()).hexdigest()


KEYS = {
    " ": "spc", "\n": "ret", "\t": "tab", "-": "minus", "=": "equal",
    "[": "bracket_left", "]": "bracket_right", ";": "semicolon",
    "'": "apostrophe", "`": "grave_accent", "\\": "backslash", ",": "comma",
    ".": "dot", "/": "slash",
}
SHIFTED = {
    "!": "1", "@": "2", "#": "3", "$": "4", "%": "5", "^": "6", "&": "7",
    "*": "8", "(": "9", ")": "0", "_": "minus", "+": "equal", "{": "bracket_left",
    "}": "bracket_right", ":": "semicolon", '"': "apostrophe", "~": "grave_accent",
    "|": "backslash", "<": "comma", ">": "dot", "?": "slash",
}


def type_text(text):
    for ch in text:
        if ch.isalpha() and ch.isupper():
            key = "shift-" + ch.lower()
        elif ch.isalnum():
            key = ch
        elif ch in KEYS:
            key = KEYS[ch]
        elif ch in SHIFTED:
            key = "shift-" + SHIFTED[ch]
        else:
            raise SystemExit(f"cannot type {ch!r}")
        hmp(f"sendkey {key}")
        time.sleep(0.05)


def serial_sh(cmd, timeout=60):
    s = socket.socket(socket.AF_UNIX)
    s.connect(SERIAL)
    s.settimeout(1)
    mark = uuid.uuid4().hex[:8]
    # no echo and no bracketed-paste escapes from the shell; the marker is
    # split so that an echo of the command could not match it
    s.sendall(b"\nstty -echo; bind 'set enable-bracketed-paste off' 2>/dev/null\n")
    s.sendall(f"{cmd}; echo '{mark[:4]}''{mark[4:]}' $?\n".encode())
    buf = b""
    end = time.time() + timeout
    pat = re.compile(mark.encode() + rb" (\d+)")
    while time.time() < end:
        try:
            data = s.recv(65536)
        except socket.timeout:
            continue
        if not data:
            break
        buf += data
        m = pat.search(buf)
        if m:
            text = buf[:m.start()].decode(errors="replace").replace("\r", "")
            text = re.sub(r"\x1b\[[0-9;?]*[A-Za-z]", "", text)
            # drop everything up to and including an echoed command line
            idx = text.find(mark[4:] + "' $?")
            if idx >= 0:
                text = text[text.find("\n", idx) + 1:]
            # and the prompts printed before the command ran
            lines = [re.sub(r"^(\S+@\S+:[^#$\n]*[#$] )+", "", l) for l in text.split("\n")
                     if "stty -echo; bind" not in l]
            lines = [l for l in lines if not re.match(r"^\S+@\S+:[^#$]*[#$] ?$", l)]
            sys.stdout.write("\n".join(lines).lstrip("\n"))
            return int(m.group(1))
    sys.stdout.write(buf.decode(errors="replace"))
    raise SystemExit("timeout")


def main(argv):
    if len(argv) < 2:
        raise SystemExit(__doc__)
    cmd = argv[1]
    if cmd == "shot":
        shot(argv[2])
    elif cmd == "strip":
        prefix, count, secs = argv[2], int(argv[3]), float(argv[4])
        for i in range(count):
            t = time.time()
            shot(f"{prefix}-{i:03d}.png")
            time.sleep(max(0, secs - (time.time() - t)))
    elif cmd == "key":
        for k in argv[2:]:
            hmp(f"sendkey {k}")
            time.sleep(0.1)
    elif cmd == "type":
        type_text(argv[2].encode().decode("unicode_escape"))
    elif cmd == "sh":
        sys.exit(serial_sh(argv[2], float(argv[3]) if len(argv) > 3 else 60))
    elif cmd == "hmp":
        print(hmp(" ".join(argv[2:])))
    elif cmd == "wait-change":
        limit = time.time() + float(argv[2])
        last, same = None, 0
        while time.time() < limit:
            d = digest()
            same = same + 1 if d == last else 0
            last = d
            if same >= 3:
                return
            time.sleep(1)
        raise SystemExit("screen still changing")
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main(sys.argv)
