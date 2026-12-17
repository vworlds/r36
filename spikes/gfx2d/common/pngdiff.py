#!/usr/bin/env python3
# pngdiff.py a.png b.png: mean and max per-channel difference of two same-size RGB(A) PNGs (standard library only).
import struct, sys, zlib

def read(path):
    data = open(path, "rb").read()
    pos, idat, w = 8, b"", 0
    while pos < len(data):
        n, t = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if t == b"IHDR": w, h, depth, ctype = struct.unpack(">IIBB", body[:10])
        if t == b"IDAT": idat += body
        pos += 12 + n
    bpp = {2: 3, 6: 4}[ctype]
    raw, out, prev, i = zlib.decompress(idat), [], bytearray(w * bpp), 0
    for _ in range(h):
        f, line = raw[i], bytearray(raw[i + 1:i + 1 + w * bpp]); i += 1 + w * bpp
        for x in range(len(line)):
            a = line[x - bpp] if x >= bpp else 0; b = prev[x]; c = prev[x - bpp] if x >= bpp else 0
            if f == 1: line[x] = (line[x] + a) & 255
            elif f == 2: line[x] = (line[x] + b) & 255
            elif f == 3: line[x] = (line[x] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c; pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        out.append(bytes(v for k, v in enumerate(line) if k % bpp < 3)); prev = line
    return w, h, out

wa, ha, a = read(sys.argv[1]); wb, hb, b = read(sys.argv[2])
assert (wa, ha) == (wb, hb), "different sizes"
tot = mx = big = 0
for ra, rb in zip(a, b):
    for x, y in zip(ra, rb):
        d = abs(x - y); tot += d; mx = max(mx, d); big += d > 24
n = wa * ha * 3
print(f"mean diff {tot / n:.2f}/255, max {mx}, channels off by >24: {100 * big / n:.2f}%")
