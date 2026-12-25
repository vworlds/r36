#!/usr/bin/env python3
"""Drive a game page in Chrome through the DevTools protocol (Python standard library only).

Start Chrome with --remote-debugging-port=PORT and the game URL (add ?shot so the canvas can be captured), then:

  webdrive.py [--port 9333] ACTION...

Actions run in order:
  shot FILE          screenshot of the page
  key NAME SECONDS   hold a keyboard key (z, x, a, s, ArrowLeft, Enter, ...)
  tap X Y [SECONDS]  touch the canvas at canvas pixel X,Y (the skin is 680x1000; the A button is near 596,638)
  phone W H [SCALE]  become a phone with a touch screen of W x H (CSS pixels); `phone 844 390` turns it
                     (it ends with this command: start each webdrive call with it)
  fingers TYPE [X,Y ...]  touchStart, touchMove, touchEnd or touchCancel, with all the fingers that are down after it
                     (page positions in CSS pixels; none for touchEnd), for several thumbs at once
  wait SECONDS
  eval JS            run JavaScript in the page and print the result
  log                print the page's console messages collected so far
"""
import base64, json, os, socket, struct, sys, time, urllib.request

args = sys.argv[1:]
port = 9333
if args[:1] == ["--port"]:
    port, args = int(args[1]), args[2:]

targets = json.load(urllib.request.urlopen(f"http://127.0.0.1:{port}/json", timeout=5))
page = next(t for t in targets if t.get("type") == "page")
path = "/" + page["webSocketDebuggerUrl"].split("/", 3)[3]

sock = socket.create_connection(("127.0.0.1", port), timeout=30)
key = base64.b64encode(os.urandom(16)).decode()
sock.sendall(f"GET {path} HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
             f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n".encode())
resp = b""
while b"\r\n\r\n" not in resp:
    resp += sock.recv(4096)
buf = resp.split(b"\r\n\r\n", 1)[1]
logs, next_id = [], [0]


def send(method, params=None):
    next_id[0] += 1
    data = json.dumps({"id": next_id[0], "method": method, "params": params or {}}).encode()
    mask, n = os.urandom(4), len(data)
    hdr = bytes([0x81]) + (bytes([0x80 | n]) if n < 126 else bytes([0x80 | 126]) + struct.pack(">H", n)
                           if n < 65536 else bytes([0x80 | 127]) + struct.pack(">Q", n))
    sock.sendall(hdr + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))
    while True:
        m = recv()
        if m.get("method") == "Runtime.consoleAPICalled":
            logs.append(" ".join(str(a.get("value", a.get("description", ""))) for a in m["params"]["args"]))
        if m.get("id") == next_id[0]:
            if "error" in m:
                sys.exit(f"{method}: {m['error']}")
            return m.get("result", {})


def recv_exact(n):
    global buf
    while len(buf) < n:
        chunk = sock.recv(65536)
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
        if n == 126:
            n = struct.unpack(">H", recv_exact(2))[0]
        elif n == 127:
            n = struct.unpack(">Q", recv_exact(8))[0]
        msg += recv_exact(n)
        if b0 & 0x80:
            return json.loads(msg)


def evaluate(js):
    r = send("Runtime.evaluate", {"expression": js, "returnByValue": True})
    return r.get("result", {}).get("value")


def pump(seconds):   # keep reading console events while waiting
    end = time.time() + seconds
    while time.time() < end:
        send("Runtime.evaluate", {"expression": "0"})
        time.sleep(min(0.1, max(0, end - time.time())))


KEYCODES = {"Enter": 13, "Backspace": 8, "ArrowLeft": 37, "ArrowUp": 38, "ArrowRight": 39, "ArrowDown": 40}

send("Runtime.enable")
i = 0
while i < len(args):
    a = args[i]
    if a == "shot":
        data = send("Page.captureScreenshot", {"format": "png"})["data"]
        open(args[i + 1], "wb").write(base64.b64decode(data))
        print(args[i + 1])
        i += 2
    elif a == "key":
        name, secs = args[i + 1], float(args[i + 2])
        code = KEYCODES.get(name, ord(name.upper()) if len(name) == 1 else 0)
        keyname = name if len(name) > 1 else name.lower()
        ev = {"key": keyname, "code": name if len(name) > 1 else "Key" + name.upper(), "windowsVirtualKeyCode": code}
        send("Input.dispatchKeyEvent", dict(ev, type="keyDown"))
        pump(secs)
        send("Input.dispatchKeyEvent", dict(ev, type="keyUp"))
        i += 3
    elif a == "tap":
        x, y = float(args[i + 1]), float(args[i + 2])
        secs = float(args[i + 3]) if i + 3 < len(args) and args[i + 3].replace(".", "").isdigit() else 0.15
        r = evaluate("(() => { const c = document.getElementById('canvas'); const b = c.getBoundingClientRect();"
                     " return [b.left, b.top, b.width / c.width, b.height / c.height]; })()")
        px, py = r[0] + x * r[2], r[1] + y * r[3]
        send("Input.dispatchTouchEvent", {"type": "touchStart", "touchPoints": [{"x": px, "y": py}]})
        pump(secs)
        send("Input.dispatchTouchEvent", {"type": "touchEnd", "touchPoints": []})
        i += 4 if secs != 0.15 or (i + 3 < len(args) and args[i + 3].replace(".", "").isdigit()) else 3
    elif a == "phone":
        scale = float(args[i + 3]) if i + 3 < len(args) and args[i + 3].replace(".", "").isdigit() else 0
        send("Emulation.setDeviceMetricsOverride", {"width": int(args[i + 1]), "height": int(args[i + 2]), "deviceScaleFactor": scale or 3, "mobile": True})
        send("Emulation.setTouchEmulationEnabled", {"enabled": True, "maxTouchPoints": 5})
        i += 4 if scale else 3
    elif a == "fingers":
        kind, points = args[i + 1], []
        i += 2
        while i < len(args) and "," in args[i] and args[i].replace(",", "").replace(".", "").isdigit():
            x, y = args[i].split(",")
            points.append({"x": float(x), "y": float(y), "id": len(points)})
            i += 1
        send("Input.dispatchTouchEvent", {"type": kind, "touchPoints": points})
    elif a == "wait":
        pump(float(args[i + 1]))
        i += 2
    elif a == "eval":
        print(json.dumps(evaluate(args[i + 1])))
        i += 2
    elif a == "log":
        print("\n".join(logs))
        i += 1
    else:
        sys.exit(f"unknown action {a}")
