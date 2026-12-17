#!/usr/bin/env python3
# Writes the benchmark's pixel art (robot.png, coin.png, brick.png, heart.png) with the standard library only.
import struct, sys, zlib, math, os

def png(path, w, h, px):
    raw = b"".join(b"\0" + bytes(c for p in px[y * w:(y + 1) * w] for c in p) for y in range(h))
    def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))

def canvas(w, h): return [(0, 0, 0, 0)] * (w * h)
def rect(px, w, x0, y0, rw, rh, c):
    for y in range(y0, y0 + rh):
        for x in range(x0, x0 + rw):
            if 0 <= x < w and 0 <= y < len(px) // w: px[y * w + x] = c

out = sys.argv[1]
os.makedirs(out, exist_ok=True)
# robot: 4 walking frames of 48x48
W = 48; px = canvas(W * 4, W)
for f in range(4):
    o = f * W; leg = [0, 4, 0, -4][f]
    rect(px, W * 4, o + 12, 8, 24, 20, (200, 210, 220, 255)); rect(px, W * 4, o + 16, 14, 6, 6, (40, 200, 255, 255))
    rect(px, W * 4, o + 26, 14, 6, 6, (40, 200, 255, 255)); rect(px, W * 4, o + 22, 2, 4, 6, (255, 80, 80, 255))
    rect(px, W * 4, o + 10, 28, 28, 12, (120, 130, 150, 255))
    rect(px, W * 4, o + 14 + leg, 40, 7, 8, (60, 60, 70, 255)); rect(px, W * 4, o + 27 - leg, 40, 7, 8, (60, 60, 70, 255))
png(f"{out}/robot.png", W * 4, W, px)
# coin: 6 spinning frames of 16x16
C = 16; px = canvas(C * 6, C)
for f in range(6):
    hw = max(1, int(abs(math.cos(f * math.pi / 6)) * 7))
    for y in range(C):
        for x in range(C):
            dx, dy = (x - 7.5) / hw, (y - 7.5) / 7.5
            if dx * dx + dy * dy <= 1: px[y * C * 6 + f * C + x] = (255, 200 + (x * 3) % 40, 40, 255)
png(f"{out}/coin.png", C * 6, C, px)
# brick: 32x32, opaque
B = 32; px = [(150, 70, 50, 255)] * (B * B)
for y in range(B):
    for x in range(B):
        if y % 16 == 0 or (x + (8 if (y // 16) % 2 else 0)) % 16 == 0: px[y * B + x] = (90, 40, 30, 255)
png(f"{out}/brick.png", B, B, px)
# heart: 24x24
H = 24; px = canvas(H, H)
for y in range(H):
    for x in range(H):
        u, v = (x - 11.5) / 10, (11 - y) / 10
        if (u * u + v * v - 1) ** 3 - u * u * v ** 3 <= 0: px[y * H + x] = (230, 40, 60, 255)
png(f"{out}/heart.png", H, H, px)
print("assets written to", out)
