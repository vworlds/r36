#!/usr/bin/env python3
"""Draws the long hair, dresses, crowns and cloaks of the character maker: sdk/characters/art/drawn/*.png. Plain Python.
Run it, then make_characters.py. The pictures look left, on the sheets parts.txt explains; light comes from the front."""
import math, os, struct, zlib

OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'characters/art/drawn')
BLACK, INK = '000000', '1c1e21'
HAIR = ('8a8a8a', 'b4b4b4', 'd9d9d9', 'ffffff')   # greys: the maker gives them the character's colour


class Sheet:
    def __init__(self, w=32, h=32): self.w, self.h, self.p = w, h, {}
    def put(self, x, y, c):
        if 0 <= x < self.w and 0 <= y < self.h and c: self.p[x, y] = c
    def span(self, y, x0, x1, c):
        for x in range(x0, x1 + 1): self.put(x, y, c(x, y) if callable(c) else c)
    def rows(self, y, spans, c):
        for i, (a, b) in enumerate(spans): self.span(y + i, a, b, c)
    def text(self, x, y, lines, colours):
        for j, line in enumerate(lines):
            for i, ch in enumerate(line):
                if ch in colours: self.put(x + i, y + j, colours[ch])
    def outline(self, ink, where=lambda x, y: True):
        for x, y in list(self.p):
            for q in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
                if q not in self.p and where(*q): self.put(*q, ink + '#')   # (marked, so that a line does not grow another)
        self.p = {k: v.rstrip('#') for k, v in self.p.items()}
        return self
    def over(self, other): self.p.update(other.p); return self
    def save(self, name):
        rgba = lambda c: bytes.fromhex(c) + (b'' if len(c) == 8 else b'\xff')
        raw = b''.join(b'\0' + b''.join(rgba(self.p[x, y]) if (x, y) in self.p else bytes(4) for x in range(self.w)) for y in range(self.h))
        chunk = lambda t, b: struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b))
        with open(os.path.join(OUT, name + '.png'), 'wb') as f:
            f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', self.w, self.h, 8, 6, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


# ------------------------------------------------------------------------------------------------------------- hair
# On a 32x40 sheet, the middle of the head at 16,16. The face is from x=8 to 18, the chin at y=22, the waist at y=30.

CAP = [(11, 18), (9, 20), (8, 21), (7, 21), (7, 22), (6, 22), (6, 22), (6, 22)]   # from y=7: the top of the head
FRINGES = {   # what the hair leaves free of the face, from y=12: (first, last) of each row
    'middle': [(13, 13), (12, 14), (10, 16), (9, 17), (8, 18), (8, 18), (8, 18), (9, 18)],
    'side': [None, (9, 11), (8, 13), (8, 15), (8, 17), (8, 18), (8, 18), (9, 18)],
    'straight': [None, None, None, (8, 17), (8, 18), (8, 18), (8, 18), (9, 18)],
    'back': [None, (9, 16), (8, 17), (8, 18), (8, 18), (8, 18), (8, 18), (9, 18)]}


def strand(x, y, wave=0.0):   # which grey a lock of hair has here
    k = (x + round(wave * math.sin(y * .8))) % 4
    return HAIR[(2, 3, 2, 1)[k]]


def cap(fringe, sides=20, back=20, wave=0.0):
    """The hair on the head: down to y=sides in front of the ears and to y=back behind."""
    s, free = Sheet(32, 40), FRINGES[fringe]
    for i in range(max(sides, back) - 6):
        y = 7 + i; a, b = CAP[min(i, 7)]
        for x in range(a, b + 1):
            hole = free[min(y - 12, 7)] if y >= 12 else None
            if hole and hole[0] <= x <= hole[1]: continue
            if (x < 12 and y > sides) or (x >= 12 and y > back): continue
            shine = 9 <= y <= 11 and (x + y) % 2 == 0 and 9 < x < 18
            s.put(x, y, HAIR[3] if shine else HAIR[1] if x > 20 else strand(x, y, wave) if y > 9 else HAIR[2])
    for (x, y), c in list(s.p.items()):   # the ends over the face are darker
        if y > 11 and (x, y + 1) not in s.p: s.p[x, y] = HAIR[0]
    return s.outline(INK, lambda x, y: not (8 <= x <= 18 and y >= 12))


def mass(bottom, spread=0, wave=0.0, ragged=1):
    """Loose hair that falls behind the shoulders."""
    s = Sheet(32, 40)
    for y in range(14, bottom + 1):
        w = round(spread * min(1, (y - 14) / 8) + wave * math.sin(y * 1.1)); a, b = 7 - w, 22 + round(spread * min(1, (y - 14) / 8) + wave * math.sin(y * 1.1 + 1))
        for x in range(a, b + 1):
            if y > bottom - 3 and (x < a + y - bottom + 3 or x > b - y + bottom - 3): continue
            if ragged and y == bottom and x % 4 == 0: continue
            s.put(x, y, HAIR[0] if y > bottom - 1 or x > b - 2 else strand(x, y, wave) if x % 4 != 3 else HAIR[1])
    return s.outline(INK)


def braid(s, x, y0, y1, lean=0.0, wide=4):
    """A plait: round knots with a notch between them, each shining on the other side; a tie and a loose tip."""
    b, knots = Sheet(s.w, s.h), (y1 - 2 - y0) // 3
    for k in range(knots):
        for j in range(3):
            y = y0 + k * 3 + j; c = x + round(lean * k * 3); thin = 1 if j == 2 else 0
            for i in range(thin, wide - thin):
                q = i if k % 2 == 0 else wide - 1 - i
                b.put(c + i, y, HAIR[0] if j == 2 else HAIR[3] if q < 2 and j == 0 else HAIR[2] if q < wide - 1 else HAIR[1])
    y = y0 + knots * 3; c = x + round(lean * knots * 3)
    b.span(y, c + 1, c + wide - 2, INK); b.span(y + 1, c, c + wide - 1, HAIR[2]); b.span(y + 2, c + 1, c + wide - 2, HAIR[1])
    return s.over(b.outline(INK))


def ball(s, cx, cy, r):
    b = Sheet(s.w, s.h)
    for y in range(int(cy - r - 1), int(cy + r + 2)):
        for x in range(int(cx - r - 1), int(cx + r + 2)):
            d = math.hypot(x - cx, y - cy)
            if d <= r + .3: b.put(x, y, HAIR[3] if x < cx and y < cy else HAIR[0] if d > r - .6 and y > cy else HAIR[1] if (x + y) % 3 == 0 else HAIR[2])
    return s.over(b.outline(INK))


def plait_band(s, y=9):   # a thin plait round the head
    for x in range(7, 23):
        t = round(((x - 14.5) / 8) ** 2 * 4); k = x % 4
        s.put(x, y + t - 1, HAIR[0]); s.put(x, y + t, INK if k == 3 else HAIR[3]); s.put(x, y + t + 1, INK if k == 1 else HAIR[3 if k == 2 else 2]); s.put(x, y + t + 2, INK if k != 3 else HAIR[0])
    return s


def tail(s, path):
    """A ponytail through these points (x, y, half width)."""
    t = Sheet(s.w, s.h)
    for (x0, y0, r0), (x1, y1, r1) in zip(path, path[1:]):
        for i in range(13):
            u = i / 12; cx, cy, r = x0 + (x1 - x0) * u, y0 + (y1 - y0) * u, r0 + (r1 - r0) * u
            for y in range(int(cy - r), int(cy + r + 2)):
                for x in range(int(cx - r), int(cx + r + 2)):
                    if math.hypot(x - cx, y - cy) <= r: t.put(x, y, HAIR[3] if x - cx < -r / 3 else HAIR[1] if x - cx > r / 2 else HAIR[2])
    return s.over(t.outline(INK))


def hairs():
    cap('middle', 23, 23).save('hair_long'); mass(31, 1).save('hair_long_behind')
    cap('side', 22, 23, 1.2).save('hair_wavy'); mass(30, 2, 1.2).save('hair_wavy_behind')
    cap('straight', 21, 22).save('hair_princess'); mass(33, 2).save('hair_princess_behind')
    tail(Sheet(32, 40), [(21, 9, 2), (25, 10, 2.6), (27, 16, 3), (27, 22, 2.4), (25, 27, 1)]).save('hair_ponytail_behind'); cap('side', 19, 18).save('hair_ponytail')
    braid(cap('side', 19, 20), 5, 20, 31).save('hair_braid')
    braid(braid(cap('middle', 18, 19), 4, 18, 29), 21, 18, 29).save('hair_two_braids')
    ball(cap('side', 18, 18), 18, 5.5, 3.6).save('hair_bun')
    ball(cap('back', 18, 18), 23, 17, 3.2).save('hair_low_bun')
    plait_band(cap('back', 18, 19)).save('hair_braided_crown')
    plait_band(cap('middle', 22, 23)).save('hair_half_up'); mass(31, 1).save('hair_half_up_behind')
    cap('back', 18, 19).save('hair_back_braid'); braid(Sheet(32, 40), 21, 17, 34, .12, 5).save('hair_back_braid_behind')


# ---------------------------------------------------------------------------------------------------------- clothes
# On the 32x32 sheets of shirts: the body from x=10 to 21 and y=11 to 20, the sleeves at its sides.

CLOTHS = {   # dark, middle, light, and the colour of its trimmings
    'rose': ('a8456a', 'd4688c', 'f0a0b4', 'fff0e0'), 'sky': ('3a62a8', '5a8ed0', '9cc4ec', 'ffffff'), 'moss': ('2f5a34', '4a8248', '7cae5c', 'f0d878'),
    'wine': ('5c1430', '8a2040', 'b43c54', 'f0c048'), 'violet': ('4a2a74', '7044a4', '9c70cc', 'f0c048'), 'cream': ('b89c80', 'e4d0b0', 'fbf2dc', 'd0a040'),
    'earth': ('5e3c28', '86583a', 'ac7c50', 'e8d8b4'), 'night': ('1a2040', '2c3866', '4c5c94', 'd0dcf0')}


def bodice(name, colour, neck='round', front='plain', sleeves='long', belt=None):
    d, m, l, trim = CLOTHS[colour]; s = Sheet()
    spans = [(13, 18), (12, 19), (11, 20), (11, 20), (11, 20), (11, 20), (11, 20), (11, 20)]
    s.rows(12, spans, lambda x, y: l if x < 14 else d if x > 18 else m)
    s.span(18, 11, 20, belt or trim); s.span(19, 11, 20, d)
    if neck == 'square': s.span(12, 13, 17, None); [s.p.pop((x, 12), None) for x in range(13, 18)]; s.span(13, 12, 18, trim)
    elif neck == 'lace': s.span(12, 13, 18, trim); [s.put(x, 13, trim) for x in range(12, 20, 2)]
    else: s.span(12, 13, 18, trim)
    if front == 'laced':
        for y in range(14, 18): s.put(15, y, d); s.put(14 if y % 2 else 16, y, trim)
    elif front == 'flowers':
        for x, y in ((13, 15), (16, 14), (18, 16), (15, 17)): s.put(x, y, trim); s.put(x + 1, y, d)
    elif front == 'panel':
        for y in range(14, 18): s.span(y, 14, 16, trim if (y % 2) else 'ffffff'); s.put(13, y, d); s.put(17, y, d)
    elif front == 'gem': s.put(15, 14, trim); s.put(14, 15, trim); s.put(16, 15, trim); s.put(15, 15, 'd83c50'); s.put(15, 16, trim)
    elif front == 'sash':
        for i in range(6): s.put(12 + i, 13 + i - (i > 4), trim); s.put(13 + i, 13 + i - (i > 4), trim)
    s.outline(BLACK)
    for y in (11,): [s.p.pop((x, y), None) for x in range(13, 19)]
    if neck == 'square': [s.p.pop((x, 12), None) for x in range(13, 18)]
    far = {'long': [(6, 7), (5, 7), (4, 7), (4, 6)], 'puff': [(5, 7), (4, 7), (4, 7)], 'wide': [(6, 7), (4, 7), (3, 7), (2, 6), (2, 4)]}[sleeves]
    for near in (False, True):
        q = Sheet()
        for i, (a, b) in enumerate(far):
            for x in range(a, b + 1):
                c = trim if i == len(far) - 1 and sleeves != 'long' or (sleeves == 'long' and x == 4) else l if i == 0 else m
                q.put(31 - x if near else x, 12 + i, c)
        s.over(q.outline(BLACK, lambda x, y: x != (23 if near else 8)))
    s.save('bodice_' + name)


def skirt(name, colour, front='plain', last=23, wide=2, hem=True):
    """Hangs from the waist, over the legs; the feet show under it."""
    d, m, l, trim = CLOTHS[colour]; s = Sheet()
    for y in range(17, last + 1):
        g = round(wide * (y - 17) / (last - 17)); a, b = 11 - g, 20 + g
        for x in range(a, b + 1):
            fold = (x - round((x - 15.5) * (y - 17) * .06)) % 4
            s.put(x, y, d if fold == 3 or x == b else l if fold == 0 and x < 17 else m)
        if hem and y == last: s.span(y, a, b, trim)
        if front == 'apron' and y > 17: s.span(y, 12, 17, lambda x, y: 'c8b898' if x in (12, 17) or y == last else 'f4ead4')
        if front == 'panel': s.span(y, 14 - (y > 20), 17 + (y > 20), lambda x, y: 'fbf2dc' if (x + y) % 2 else trim)
        if front == 'flowers' and y in (19, 21, 23) and y < last: [s.put(x, y, trim) for x in range(a + 1 + y % 4, b, 4)]
        if front == 'layers' and y in (19, 21, 23) and y < last: s.span(y, a, b, lambda x, y: l if x % 2 else trim)
    s.outline(BLACK).save('skirt_' + name)
    legs = Sheet()   # stockings and shoes
    for x in (11, 20): legs.rows(18, [(x, x + 1)] * 5, 'e8dcc8'); legs.span(23, x - 1, x + 1, d)
    legs.outline(BLACK).save('shoes_' + name)


def clothes():
    for a in (('rose', 'rose', 'lace', 'plain', 'puff'), ('sky', 'sky', 'round', 'flowers', 'long'), ('moss', 'moss', 'square', 'laced', 'long'), ('royal', 'wine', 'square', 'gem', 'wide'),
              ('violet', 'violet', 'lace', 'panel', 'wide'), ('cream', 'cream', 'square', 'flowers', 'puff'), ('village', 'earth', 'square', 'laced', 'puff'), ('night', 'night', 'round', 'sash', 'long')): bodice(*a)
    skirt('rose', 'rose', 'layers', 25, 5); skirt('sky', 'sky', 'flowers', 25, 4); skirt('moss', 'moss'); skirt('royal', 'wine', 'panel', 25, 5); skirt('violet', 'violet', 'panel', 25, 4)
    skirt('cream', 'cream', 'layers', 25, 4); skirt('village', 'earth', 'apron', hem=False); skirt('night', 'night', 'plain', 24, 3); skirt('short', 'moss', last=21, wide=1); skirt('short_red', 'wine', last=21, wide=1)


# --------------------------------------------------------------------------------------------------- on the head, on the back

GOLD = {'k': BLACK, 'd': 'a86c1c', 'g': 'e8a82c', 'l': 'ffe07c', 'r': 'd83c50', 'b': '4a8ee0', 'w': 'ffffff', 'p': 'f08cb4', 'v': '4a8248', 'n': '7cae5c'}
SILVER = dict(GOLD, d='7c8ca4', g='c4d0e0', l='ffffff')


def band(colours, y=9, thick=2, bow=None):   # an arc over the hair, from ear to ear
    s = Sheet(32, 40)
    for x in range(7, 23):
        t = round(((x - 14.5) / 8) ** 2 * 5)
        for i in range(thick): s.put(x, y + t + i, colours[0] if i == 0 and x < 17 else colours[1] if x < 20 else colours[2])
    s.outline(colours[3] if len(colours) > 3 else colours[2])
    if bow: s.text(*bow, ['kkk.kkk', 'klgkglk', 'kgddggk', 'klgkgdk', 'kkk.kkk'], {'k': BLACK, 'l': colours[0], 'g': colours[1], 'd': colours[2]})
    return s


def heads():
    band(('f0a0b4', 'd4688c', 'a8456a', '6c2844')).save('hairband_rose'); band(('9cc4ec', '5a8ed0', '3a62a8', '20386c'), bow=(17, 5)).save('hairband_bow')
    s = Sheet(32, 40); s.text(18, 3, ['kkkk.kkkk', 'krrrkrrrk', 'krddrddrk', 'krrdkdrrk', 'kkrk.krkk', '.kk...kk.'], dict(GOLD, d='8a2040')); s.save('ribbon_bow')
    s = band(('ffffff', 'c4d0e0', '7c8ca4', '4c586c'), 9, 1); s.text(10, 5, ['....k....', '...klk...', '..kkbkk..', '.klgbglk.', 'kgkglgkgk'], SILVER); s.save('tiara')
    s = Sheet(32, 40); s.text(8, 4, ['.k...k...k...k', 'klk.klk.klk.kk', 'kggkgggkggdkdk', 'klggggggggggdk', 'kgrgglbglgrgdk', 'kkgggggggggdkk', '..kkkkkkkkkk..'], GOLD); s.save('princess_crown')
    s = Sheet(32, 40); s.text(7, 1, ['......kkk.......', '.k...klwlk...k..', 'klk..kgrgk..klk.', 'kglkkrgggrkkggk.', 'kgglrrgglrrgggdk', 'kglggggggggggddk', 'kgrgglbglgrgbgdk', 'klggggggggggggdk', 'kwwwwwwwwwwwwwwk', '.kkkkkkkkkkkkkk.'], GOLD); s.save('queen_crown')
    s = Sheet(32, 40)
    for x in range(7, 23):
        t = round(((x - 14.5) / 8) ** 2 * 5); s.put(x, 8 + t, '4a8248' if x % 2 else '7cae5c'); s.put(x, 9 + t, '2f5a34' if x % 3 else '7cae5c')
    for i, x in enumerate((7, 11, 15, 19, 22)):
        t = round(((x - 14.5) / 8) ** 2 * 5); c = ('f08cb4', 'fff4e0', 'd83c50', 'f0c048', 'fff4e0')[i]
        for q in ((0, -1), (-1, 0), (1, 0), (0, 1)): s.put(x + q[0], 8 + t + q[1], c)
        s.put(x, 8 + t, 'a86c1c' if c != 'f0c048' else 'd83c50')
    s.outline('1c3820').save('flower_wreath')
    for name, (d, m, l, trim) in (('red', ('8a2040', 'b43c54', 'd86c74', 'f4ead4')), ('linen', ('b89c80', 'dccab0', 'f4ead4', 'c08060'))):   # headscarves, tied behind
        s = Sheet(32, 40)
        for i in range(13):
            a, b = CAP[min(i, 7)]
            for x in range(a - (i > 3), b + 2):
                y = 6 + i
                if y >= 12 and (11 if y == 12 else 10 if y == 13 else 9 if y < 16 else 8) <= x <= 18 - (y > 16): continue
                s.put(x, y, trim if (y >= 11 and 7 <= x <= 19 and (x in (7, 19) or y == 11)) else l if x < 13 and y < 10 else d if x > 20 else m)
        for x, y in ((11, 8), (15, 9), (19, 9), (21, 13), (13, 10), (20, 16)): s.put(x, y, trim)
        s.rows(18, [(20, 24), (21, 25), (23, 26), (24, 25)], lambda x, y: d if x > 23 else m); s.outline(BLACK, lambda x, y: not (8 <= x <= 18 and y >= 12)).save('headscarf_' + name)
    s = band(('ffe07c', 'e8a82c', 'a86c1c', '70440c'), 9, 1); s.save('veil')
    s = Sheet(32, 40)
    for y in range(8, 33):
        g = min(3, (y - 8) // 5); a, b = (8 - min(2, (y - 8) // 2), 22 + min(1, (y - 8) // 2) + g)
        s.span(y, a, b, lambda x, y: 'c8d4e8' if (x + y // 6) % 5 == 0 else 'f4f8ff' if (x + y // 6) % 5 == 2 else 'e0e8f4')
    s.outline('7c8ca4').save('veil_behind')


def cape(name, colour, last, spread, collar=None, trim=False):
    d, m, l, t = CLOTHS[colour]; s = Sheet()   # wider at the back
    for y in range(12, last + 1):
        g = round(spread * ((y - 12) / (last - 12)) ** .8); a, b = 11 - g, 21 + round(g * 1.3)
        for x in range(a, b + 1): fold = (x + round((x - 15.5) * (y - 12) * -.04)) % 5; s.put(x, y, d if fold in (0, 4) else l if fold == 2 and y > 14 else m)
        if trim and y == last: s.span(y, a, b, t)
    s.outline(BLACK).save('cape_' + name)
    if collar == 'fur':
        c = Sheet(); c.rows(12, [(10, 21), (9, 22), (10, 21)], lambda x, y: 'fbf6ec' if (x + y) % 3 else 'c4b8a8'); c.put(13, 13, '3c3028'); c.put(18, 14, '3c3028'); c.outline(BLACK).save('collar_' + name)
    elif collar:
        c = Sheet(); c.rows(11, [(11, 20), (10, 21), (9, 22), (8, 23), (8, 23)], lambda x, y: t if y == 15 else l if x < 13 else d if x > 19 else m); c.put(15, 12, 'e8a82c'); c.put(16, 12, 'ffe07c'); c.outline(BLACK).save('collar_' + name)


def backs():
    cape('long_red', 'wine', 25, 6, trim=True); cape('long_blue', 'sky', 25, 6, trim=True); cape('fur', 'violet', 25, 6, 'fur', True); cape('mantle', 'moss', 18, 3, 'mantle')


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True); hairs(); clothes(); heads(); backs(); print(len(os.listdir(OUT)), 'pictures')
