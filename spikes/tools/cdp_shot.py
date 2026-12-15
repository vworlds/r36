#!/usr/bin/env python3
"""Take a screenshot of the page in a remote Chromium via the DevTools protocol (stdlib only).
usage: cdp_shot.py OUT.png [port]   (port forwarded with ssh -L 9222:127.0.0.1:9222)"""
import base64, json, os, socket, struct, sys, urllib.request

out = sys.argv[1]
port = int(sys.argv[2]) if len(sys.argv) > 2 else 9222
targets = json.load(urllib.request.urlopen(f"http://127.0.0.1:{port}/json", timeout=5))
page = next(t for t in targets if t.get("type") == "page")
path = page["webSocketDebuggerUrl"].split(f":{port}", 1)[1] if f":{port}" in page["webSocketDebuggerUrl"] else "/" + page["webSocketDebuggerUrl"].split("/", 3)[3]

s = socket.create_connection(("127.0.0.1", port), timeout=30)
key = base64.b64encode(os.urandom(16)).decode()
s.sendall(f"GET {path} HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
          f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n".encode())
resp = b""
while b"\r\n\r\n" not in resp:
    resp += s.recv(4096)
if b" 101 " not in resp.split(b"\r\n")[0]:
    sys.exit("handshake failed: " + resp.split(b"\r\n")[0].decode())
buf = resp.split(b"\r\n\r\n", 1)[1]

def send(obj):
    data = json.dumps(obj).encode()
    mask = os.urandom(4)
    hdr = bytes([0x81])
    n = len(data)
    hdr += bytes([0x80 | n]) if n < 126 else (bytes([0x80 | 126]) + struct.pack(">H", n) if n < 65536 else bytes([0x80 | 127]) + struct.pack(">Q", n))
    s.sendall(hdr + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))

def recv_exact(n):
    global buf
    while len(buf) < n:
        chunk = s.recv(65536)
        if not chunk:
            raise EOFError
        buf += chunk
    d, buf = buf[:n], buf[n:]
    return d

def recv():
    msg = b""
    while True:
        b0, b1 = recv_exact(2)
        n = b1 & 0x7F
        if n == 126: n = struct.unpack(">H", recv_exact(2))[0]
        elif n == 127: n = struct.unpack(">Q", recv_exact(8))[0]
        msg += recv_exact(n)
        if b0 & 0x80:
            return json.loads(msg)

send({"id": 1, "method": "Page.captureScreenshot", "params": {"format": "png"}})
while True:
    m = recv()
    if m.get("id") == 1:
        if "error" in m:
            sys.exit(str(m["error"]))
        open(out, "wb").write(base64.b64decode(m["result"]["data"]))
        print(out)
        break
