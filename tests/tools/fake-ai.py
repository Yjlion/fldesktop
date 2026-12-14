#!/usr/bin/env python3
# A fake OpenAI-compatible server for tests/ai-chat-smoke.sh: lists one
# model, streams a fixed reply, and makes a plain red picture. Every request
# body is written to <log> so the test can check what the app sent.
# usage: fake-ai.py <port> <log>
import base64, json, struct, sys, zlib
from http.server import BaseHTTPRequestHandler, HTTPServer

PORT, LOG = int(sys.argv[1]), sys.argv[2]


def red_png(w=64, h=64):
    raw = b"".join(b"\0" + b"\xdc\x20\x20" * w for _ in range(h))
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


class H(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def send_json(self, obj):
        b = json.dumps(obj).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(b)))
        self.end_headers()
        self.wfile.write(b)

    def do_GET(self):
        if self.path.endswith("/models"):
            self.send_json({"object": "list", "data": [{"id": "mock-model", "object": "model"}]})
        else:
            self.send_error(404)

    def do_POST(self):
        body = self.rfile.read(int(self.headers.get("Content-Length", 0)))
        with open(LOG, "a") as f:
            f.write(self.path + " " + body.decode("utf-8", "replace") + "\n")
        if self.path.endswith("/chat/completions"):
            req = json.loads(body)
            if not req.get("stream"):
                self.send_json({"choices": [{"message": {"role": "assistant", "content": "Hello from the mock."}}]})
                return
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream")
            self.end_headers()
            for piece in ["<think>Thinking it over.</think>", "Hello ", "from the **mock**", "."]:
                d = {"choices": [{"index": 0, "delta": {"content": piece}}]}
                self.wfile.write(b"data: " + json.dumps(d).encode() + b"\n\n")
                self.wfile.flush()
            self.wfile.write(b"data: [DONE]\n\n")
        elif self.path.endswith("/images/generations"):
            self.send_json({"data": [{"b64_json": base64.b64encode(red_png()).decode()}]})
        else:
            self.send_error(404)


HTTPServer(("127.0.0.1", PORT), H).serve_forever()
