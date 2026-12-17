#!/usr/bin/env python3
"""Makes the platformer's pixel art and its Tiled map (assets/). Plain Python, no packages:
python3 art/make_assets.py. The map can then be opened and edited in Tiled (assets/level1.tmj)."""
import json
import os
import struct
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', 'assets')


def png(path, w, h, pixels):
    """pixels: list of rows of (r, g, b, a)."""
    raw = b''.join(b'\0' + b''.join(struct.pack('4B', *p) for p in row) for row in pixels)

    def chunk(kind, data):
        c = kind + data
        return struct.pack('>I', len(data)) + c + struct.pack('>I', zlib.crc32(c) & 0xffffffff)

    data = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0))
    data += chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b'')
    with open(path, 'wb') as f:
        f.write(data)


class Canvas:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.p = [[(0, 0, 0, 0)] * w for _ in range(h)]

    def set(self, x, y, c):
        if 0 <= x < self.w and 0 <= y < self.h:
            self.p[y][x] = c if len(c) == 4 else c + (255,)

    def rect(self, x, y, w, h, c):
        for j in range(y, y + h):
            for i in range(x, x + w):
                self.set(i, j, c)

    def art(self, ox, oy, rows, palette):
        """Draws a picture written as text: one character per pixel, '.' is transparent."""
        for j, row in enumerate(rows):
            for i, ch in enumerate(row):
                if ch != '.':
                    self.set(ox + i, oy + j, palette[ch])

    def save(self, name):
        png(os.path.join(OUT, name), self.w, self.h, self.p)


GRASS, GRASS_DARK = (92, 184, 72), (58, 130, 52)
DIRT, DIRT_DARK, DIRT_LIGHT = (150, 98, 58), (112, 70, 42), (178, 124, 78)
STONE, STONE_DARK, STONE_LIGHT = (132, 136, 150), (92, 96, 112), (170, 174, 188)


def tileset():
    c = Canvas(128, 32)
    # 0 grass on dirt, 1 dirt (solid)
    for t in (0, 1):
        x = t * 16
        c.rect(x, 0, 16, 16, DIRT)
        for (i, j) in ((3, 6), (10, 9), (6, 13), (13, 4), (1, 11)):
            c.set(x + i, j, DIRT_DARK)
            c.set(x + i + 1, j, DIRT_LIGHT)
    c.rect(0, 0, 16, 4, GRASS)
    for i in range(0, 16, 3):
        c.set(i, 4, GRASS_DARK)
        c.set(i + 1, 4, GRASS)
    # 2 stone bricks (solid)
    c.rect(32, 0, 16, 16, STONE)
    for j in (0, 8):
        c.rect(32, j, 16, 1, STONE_DARK)
    for (i, j) in ((32, 0), (40, 8)):
        c.rect(i, j, 1, 8, STONE_DARK)
    c.rect(33, 1, 15, 1, STONE_LIGHT)
    c.rect(33, 9, 7, 1, STONE_LIGHT)
    c.rect(41, 9, 7, 1, STONE_LIGHT)
    # 3 wooden plank (thin platform, see-through below)
    c.rect(48, 0, 16, 5, (170, 112, 60))
    c.rect(48, 0, 16, 1, (206, 150, 92))
    c.rect(48, 4, 16, 1, (110, 70, 36))
    c.rect(51, 5, 2, 3, (110, 70, 36))
    c.rect(59, 5, 2, 3, (110, 70, 36))
    # 4 bush, 5 flower (decoration)
    c.art(64, 0, [
        '................', '................', '................', '................',
        '................', '................', '.....GGGG.......', '...GGgGGGGG.....',
        '..GGGGGGgGGGG...', '.GGgGGGGGGGGGG..', '.GGGGGGGgGGGGGG.', 'GGGGgGGGGGGGgGGG',
        'GGGGGGGGGGGGGGGG', 'GgGGGGGgGGGGGGGG', 'GGGGGGGGGGGgGGGG', 'GGGGGGGGGGGGGGGG'],
        {'G': GRASS, 'g': GRASS_DARK})
    c.art(80, 0, [
        '................', '................', '................', '................',
        '................', '................', '......YY........', '.....YRRY.......',
        '.....YRRY.......', '......YY........', '.......g........', '.......g..gg....',
        '....gg.g.g......', '......gg........', '.......g........', '.......g........'],
        {'Y': (250, 220, 70), 'R': (230, 80, 90), 'g': GRASS_DARK})
    # 6 spikes (hurt)
    c.art(96, 0, [
        '................', '................', '................', '................',
        '................', '................', '................', '................',
        '..W.....W.....W.', '..L.....L.....L.', '.LSL...LSL...LSL', '.LSL...LSL...LSL',
        'LSSSL.LSSSL.LSSS', 'LSSSL.LSSSL.LSSS', 'SSSSSSSSSSSSSSSS', 'DDDDDDDDDDDDDDDD'],
        {'W': (255, 255, 255), 'L': STONE_LIGHT, 'S': STONE, 'D': STONE_DARK})
    # 7 flag
    c.art(112, 0, [
        '.P..............', '.PRRRRRRR.......', '.PRRRRRRRRR.....', '.PRRWWRRRRRRR...',
        '.PRRWWRRRRRR....', '.PRRRRRRRR......', '.PRRRRR.........', '.P..............',
        '.P..............', '.P..............', '.P..............', '.P..............',
        '.P..............', '.P..............', 'PPP.............', 'PPP.............'],
        {'P': (220, 220, 230), 'R': (232, 64, 72), 'W': (255, 255, 255)})
    # 8 crate (solid)
    c.rect(0, 16, 16, 16, (196, 140, 72))
    c.rect(0, 16, 16, 2, (120, 78, 36))
    c.rect(0, 30, 16, 2, (120, 78, 36))
    c.rect(0, 16, 2, 16, (120, 78, 36))
    c.rect(14, 16, 2, 16, (120, 78, 36))
    for k in range(12):
        c.rect(2 + k, 18 + k, 2, 1, (150, 100, 50))
    c.save('tiles.png')


def hero():
    pal = {'H': (90, 54, 30), 'S': (246, 200, 160), 'E': (30, 30, 40), 'R': (60, 120, 230), 'r': (40, 86, 180),
           'B': (70, 52, 40), 'W': (255, 255, 255)}
    head = ['.....HHHHH......', '....HHHHHHH.....', '....HHSSSSS.....', '....HSSESSE.....', '....HSSSSSS.....',
            '.....SSSSS......']
    body = ['....RRRRRRR.....', '...SRRRRRRRS....', '...SRrRRRrRS....', '....RRRRRRR.....']
    legs = {
        'stand': ['.....BB.BB......', '.....BB.BB......', '.....BB.BB......', '....BBB.BBB.....'],
        'run1': ['....BB...BB.....', '...BB.....BB....', '...B.......B....', '..BB.......BB...'],
        'run2': ['.....BB.BB......', '.....BBBB.......', '......BBB.......', '.....BBB........'],
        'run3': ['.....BB..BB.....', '....BB....BB....', '....B......B....', '...BB......BB...'],
        'jump': ['....BB...BB.....', '...BB.....BB....', '..BB.......B....', '..B.............'],
    }
    frames = [('stand', 0), ('stand', 1), ('run1', 0), ('run2', 1), ('run3', 0), ('run2', 1), ('jump', 0)]
    c = Canvas(16 * len(frames), 16)
    for i, (leg, bob) in enumerate(frames):   # bob: the body one pixel lower (breathing, running)
        c.art(i * 16, 1 + bob, head + body, pal)
        c.art(i * 16, 11 + (bob if leg == 'stand' else 0), legs[leg], pal)
    c.save('hero.png')


def slime():
    pal = {'G': (120, 210, 90), 'g': (70, 150, 60), 'W': (255, 255, 255), 'E': (20, 30, 20)}
    a = ['................', '................', '................', '................', '................',
         '................', '.....GGGGGG.....', '...GGGGGGGGGG...', '..GGWEGGGGWEGG..', '..GGWEGGGGWEGG..',
         '.GGGGGGGGGGGGGG.', '.GGGGGGGGGGGGGG.', '.GGgGGGGGGGGgGG.', 'GGGGGGGGGGGGGGGG', 'gGGGGGGGGGGGGGGg',
         '.gggggggggggggg.']
    b = ['................', '................', '................', '................', '................',
         '................', '................', '................', '.....GGGGGG.....', '..GGGGGGGGGGGG..',
         '.GGGWEGGGGWEGGG.', '.GGGWEGGGGWEGGG.', 'GGGgGGGGGGGGgGGG', 'GGGGGGGGGGGGGGGG', 'gGGGGGGGGGGGGGGg',
         '.gggggggggggggg.']
    c = Canvas(32, 16)
    c.art(0, 0, a, pal)
    c.art(16, 0, b, pal)
    c.save('slime.png')


def coin():
    pal = {'Y': (255, 210, 60), 'y': (220, 150, 30), 'W': (255, 250, 200)}
    c = Canvas(64, 16)
    for f, half in enumerate((6, 4, 1, 4)):
        cx = f * 16 + 8
        for j in range(2, 14):
            dy = (j - 7.5) / 6
            span = int(half * (1 - dy * dy) ** 0.5 + 0.5)
            for i in range(cx - span, cx + span):
                edge = i in (cx - span, cx + span - 1)
                c.set(i, j, pal['y'] if edge else pal['Y'])
        if half > 2:
            c.rect(cx - 1, 5, 1, 6, pal['W'])
    c.save('coin.png')


def level():
    W, H = 160, 24
    ground = [[0] * W for _ in range(H)]
    decor = [[0] * W for _ in range(H)]
    GRASS_T, DIRT_T, STONE_T, PLANK_T, BUSH_T, FLOWER_T, SPIKE_T, FLAG_T, CRATE_T = range(1, 10)
    gaps = [(28, 31), (58, 61), (96, 100), (124, 127)]
    heights = {}
    for x in range(W):
        h = 20 if x < 40 else 18 if x < 70 else 19 if x < 110 else 17
        heights[x] = h
        if any(a <= x <= b for a, b in gaps):
            continue
        ground[h][x] = GRASS_T
        for y in range(h + 1, H):
            ground[y][x] = DIRT_T
    objects = []
    oid = [1]

    def obj(name, cls, x, y, w=0, h=0, props=None, point=False):
        o = {'id': oid[0], 'name': name, 'type': cls, 'x': x, 'y': y, 'width': w, 'height': h, 'rotation': 0,
             'visible': True}
        if point:
            o['point'] = True
        if props:
            o['properties'] = [{'name': k, 'type': 'int' if isinstance(v, int) else 'float', 'value': v}
                               for k, v in props.items()]
        oid[0] += 1
        objects.append(o)

    obj('start', '', 3 * 16, 19 * 16, point=True)
    # platforms of planks and stone, crates, coins above them
    for (x0, x1, y, t) in ((12, 16, 16, PLANK_T), (22, 26, 14, STONE_T), (33, 37, 15, PLANK_T),
                           (45, 50, 13, PLANK_T), (63, 67, 14, STONE_T), (75, 79, 12, PLANK_T),
                           (86, 90, 14, STONE_T), (102, 106, 13, PLANK_T), (114, 118, 11, PLANK_T),
                           (130, 134, 13, STONE_T)):
        for x in range(x0, x1 + 1):
            ground[y][x] = t
        for x in range(x0, x1 + 1, 2):
            obj('', 'coin', x * 16 + 8, (y - 2) * 16 + 8, point=True)
    for (x, n) in ((20, 1), (52, 2), (84, 1), (140, 2)):
        for k in range(n):
            ground[heights[x] - 1 - k][x] = CRATE_T
    for x in (43, 44, 81, 82, 83, 120):
        if ground[heights[x]][x]:
            decor[heights[x] - 1][x] = SPIKE_T
    for x in range(2, W - 4, 5):
        if ground[heights[x]][x] == GRASS_T and decor[heights[x] - 1][x] == 0 and ground[heights[x] - 1][x] == 0:
            decor[heights[x] - 1][x] = BUSH_T if x % 2 else FLOWER_T
    for (x, speed) in ((24, 40), (48, 50), (66, 60), (88, 50), (108, 70), (135, 60), (145, 80)):
        obj('', 'slime', x * 16, (heights[x] - 1) * 16, 16, 16, {'speed': speed})
    fx = W - 6
    decor[heights[fx] - 1][fx] = FLAG_T
    obj('goal', 'goal', fx * 16, (heights[fx] - 3) * 16, 16, 48)

    tiles_meta = [{'id': t - 1, 'properties': [{'name': 'collides', 'type': 'bool', 'value': True}]}
                  for t in (GRASS_T, DIRT_T, STONE_T, PLANK_T, CRATE_T)]
    tiles_meta.append({'id': SPIKE_T - 1, 'properties': [{'name': 'hurts', 'type': 'bool', 'value': True}]})
    tmj = {
        'type': 'map', 'version': '1.10', 'tiledversion': '1.10.2', 'orientation': 'orthogonal',
        'renderorder': 'right-down', 'infinite': False, 'width': W, 'height': H, 'tilewidth': 16, 'tileheight': 16,
        'nextlayerid': 4, 'nextobjectid': oid[0],
        'properties': [{'name': 'title', 'type': 'string', 'value': 'Green Hills'}],
        'tilesets': [{'firstgid': 1, 'name': 'tiles', 'image': 'tiles.png', 'imagewidth': 128, 'imageheight': 32,
                      'tilewidth': 16, 'tileheight': 16, 'tilecount': 16, 'columns': 8, 'margin': 0, 'spacing': 0,
                      'tiles': tiles_meta}],
        'layers': [
            {'id': 1, 'name': 'ground', 'type': 'tilelayer', 'width': W, 'height': H, 'x': 0, 'y': 0, 'opacity': 1,
             'visible': True, 'data': [v for row in ground for v in row]},
            {'id': 2, 'name': 'decor', 'type': 'tilelayer', 'width': W, 'height': H, 'x': 0, 'y': 0, 'opacity': 1,
             'visible': True, 'data': [v for row in decor for v in row]},
            {'id': 3, 'name': 'objects', 'type': 'objectgroup', 'x': 0, 'y': 0, 'opacity': 1, 'visible': True,
             'draworder': 'topdown', 'objects': objects},
        ],
    }
    with open(os.path.join(OUT, 'level1.tmj'), 'w') as f:
        json.dump(tmj, f, indent=1)


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    tileset()
    hero()
    slime()
    coin()
    level()
    print('assets written to', os.path.normpath(OUT))
