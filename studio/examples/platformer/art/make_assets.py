#!/usr/bin/env python3
"""Makes Hill Hopper's art and its Tiled map from Kenney's Platformer Art Complete Pack (art/kenney/, CC0: see
art/kenney/License.txt) into assets/. Needs Pillow; run it with art/make_assets.sh (in Docker). The maps can then be edited in Tiled (assets/level1.tmj).

Sizes: tiles are 32x32 (Kenney's are 70x70) and the game draws the 1024x768 screen directly, so a screen shows
32x24 tiles."""
import json
import os

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
KENNEY = os.path.join(HERE, 'kenney')
OUT = os.path.join(HERE, '..', 'assets')
T = 32   # tile size


def load(name):
    return Image.open(os.path.join(KENNEY, name + '.png')).convert('RGBA')


def scaled(im, factor):
    return im.resize((max(1, round(im.width * factor)), max(1, round(im.height * factor))), Image.LANCZOS)


def trim(im):
    return im.crop(im.getbbox())


def sheet(name, frames, cell_w, cell_h, bottom=True):
    """Puts the frames side by side, each centred in its cell (standing on the cell's bottom if bottom)."""
    out = Image.new('RGBA', (cell_w * len(frames), cell_h))
    for i, f in enumerate(frames):
        assert f.width <= cell_w and f.height <= cell_h, (name, i, f.size)
        x = i * cell_w + (cell_w - f.width) // 2
        y = cell_h - f.height if bottom else (cell_h - f.height) // 2
        out.alpha_composite(f, (x, y))
    out.save(os.path.join(OUT, name))


# Tiles, in the order of their ids (map gids are these + 1): see level()
TILES = ['grassMid', 'grassCenter', 'stoneMid', 'bridgeLogs', 'bush', 'plant', 'spikes', 'flagGreen', 'boxAlt']


def tileset():
    out = Image.new('RGBA', (8 * T, 2 * T))
    for i, name in enumerate(TILES):
        im = load(name).resize((T, T), Image.LANCZOS)
        if name == 'bridgeLogs':   # Kenney draws the logs low in the tile: put them on top, where feet land
            im = trim(im)
        out.alpha_composite(im, ((i % 8) * T + (T - im.width) // 2, (i // 8) * T))
    out.save(os.path.join(OUT, 'tiles.png'))


def hero():
    # 0-1 idle (standing, breathing), 2-7 run, 8 jump, 9 hurt. 32x44 frames.
    f = 0.42
    stand = scaled(load('p1_stand'), f)
    breathe = stand.resize((stand.width, round(stand.height * 0.96)), Image.LANCZOS)
    walk = [scaled(load('p1_walk%02d' % n), f) for n in (1, 3, 5, 7, 9, 11)]
    sheet('hero.png', [stand, breathe] + walk + [scaled(load('p1_jump'), f), scaled(load('p1_hurt'), f)], 32, 44)


def slime():
    # 0-1 wobble, 2 squashed. 36x20 frames.
    sheet('slime.png', [scaled(load('slimeWalk1'), 0.6), scaled(load('slimeWalk2'), 0.6),
                        scaled(load('slimeDead'), 0.55)], 36, 20)


def coin():
    # 0-3: the coin turning (full, then narrower). 32x32 frames.
    c = scaled(trim(load('coinGold')), 26 / trim(load('coinGold')).height)
    frames = [c.resize((max(2, round(c.width * k)), c.height), Image.LANCZOS) for k in (1, 0.7, 0.4, 0.15)]
    sheet('coin.png', frames, 32, 32, bottom=False)


def clouds():
    # 0-2: three clouds, 96x56 frames (drawn by the background layer)
    sheet('clouds.png', [scaled(load('cloud%d' % n), 0.72) for n in (1, 2, 3)], 96, 56, bottom=False)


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

    # objects become entities from the prefabs named like their class; "Component.field" properties set fields
    obj('start', 'hero', 3 * T, 19 * T, point=True)
    # platforms of planks and stone, crates, coins above them
    for (x0, x1, y, t) in ((12, 16, 16, PLANK_T), (22, 26, 14, STONE_T), (33, 37, 15, PLANK_T),
                           (45, 50, 13, PLANK_T), (63, 67, 14, STONE_T), (75, 79, 12, PLANK_T),
                           (86, 90, 14, STONE_T), (102, 106, 13, PLANK_T), (114, 118, 11, PLANK_T),
                           (130, 134, 13, STONE_T)):
        for x in range(x0, x1 + 1):
            ground[y][x] = t
        for x in range(x0, x1 + 1, 2):
            obj('', 'coin', x * T + T // 2, (y - 2) * T + T // 2, point=True)
    for (x, n) in ((20, 1), (52, 2), (84, 1), (140, 2)):
        for k in range(n):
            ground[heights[x] - 1 - k][x] = CRATE_T
    for x in (43, 44, 81, 82, 83, 120):
        if ground[heights[x]][x]:
            decor[heights[x] - 1][x] = SPIKE_T
    for x in range(2, W - 4, 5):
        if ground[heights[x]][x] == GRASS_T and decor[heights[x] - 1][x] == 0 and ground[heights[x] - 1][x] == 0:
            decor[heights[x] - 1][x] = BUSH_T if x % 2 else FLOWER_T
    for (x, speed) in ((24, 80), (48, 100), (66, 120), (88, 100), (108, 140), (135, 120), (145, 160)):
        obj('', 'slime', x * T, (heights[x] - 1) * T, T, T,
            {'Patrol.speed': float(speed)})
    fx = W - 6
    decor[heights[fx] - 1][fx] = FLAG_T
    obj('goal', 'goal', fx * T, (heights[fx] - 3) * T, T, 3 * T)

    tiles_meta = [{'id': t - 1, 'properties': [{'name': 'collides', 'type': 'bool', 'value': True}]}
                  for t in (GRASS_T, DIRT_T, STONE_T, PLANK_T, CRATE_T)]
    tiles_meta.append({'id': SPIKE_T - 1, 'properties': [{'name': 'hurts', 'type': 'bool', 'value': True}]})
    tmj = {
        'type': 'map', 'version': '1.10', 'tiledversion': '1.10.2', 'orientation': 'orthogonal',
        'renderorder': 'right-down', 'infinite': False, 'width': W, 'height': H, 'tilewidth': T, 'tileheight': T,
        'nextlayerid': 4, 'nextobjectid': oid[0],
        'properties': [{'name': 'title', 'type': 'string', 'value': 'Green Hills'}],
        'tilesets': [{'firstgid': 1, 'name': 'tiles', 'image': 'tiles.png', 'imagewidth': 8 * T, 'imageheight': 2 * T,
                      'tilewidth': T, 'tileheight': T, 'tilecount': 16, 'columns': 8, 'margin': 0, 'spacing': 0,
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
    clouds()
    level()
    print('assets written to', os.path.normpath(OUT))
