#!/usr/bin/env python3
"""Writes the levels of Slime Smash: assets/levels/01.tmj, 02.tmj ... (Tiled maps: open them in Tiled to change
them by hand instead, but then stop running this script, or move that level out of it).

A level is a map 24 tiles high and as wide as it needs (64 tiles: two screens). Its custom properties:
  title   the level's name, shown when it starts
  balls   how many cannon balls the player has
Layers: "ground" (tiles) and "objects" (the cannon, the pieces of the buildings and the slimes; their Class is
the name of a prefab in src/rules/rules.cpp). Pieces take the size of their object: one "wood" object is a plank
when it is wide and a post when it is tall. Pieces: wood, glass (breaks easily), stone (never breaks), crate, tnt
(explodes, setting off TNT near it).

Tiles come from assets/tiles.png (Kenney's Platformer Art, CC0): 0 grassMid, 1 grassCenter, 2 stoneMid,
3 bridgeLogs. All four are solid (`collides`). The logs fill only rows 3 to 13 of their tile, so that tile has a
collision shape (drawn in Tiled's tile collision editor): a rectangle there.
"""
import json
import os

T, H = 32, 24                        # tile size, map height in tiles
GROUND_Y = 21 * T                    # the top of the grass (y = 672)
GRASS_TOP, GRASS, STONE, LOGS = 1, 2, 3, 4    # map numbers (tile id + 1)
WOOD_THICK = 20                      # planks and posts
CRATE = 48
SLIME_W, SLIME_H = 44, 30


class Level:
    def __init__(self, title, balls, width):
        self.title, self.balls, self.w = title, balls, width
        self.tiles = [0] * (width * H)
        self.objects = []

    # --- tiles
    def put(self, c, r, tile):
        self.tiles[r * self.w + c] = tile

    def meadow(self, c0, c1):
        """Grass from column c0 to c1 (included), on rows 21 to 23."""
        for c in range(c0, c1 + 1):
            self.put(c, 21, GRASS_TOP)
            for r in (22, 23):
                self.put(c, r, GRASS)

    def rock(self, c0, c1, top_row):
        """A block of stone tiles from top_row down to the bottom."""
        for c in range(c0, c1 + 1):
            for r in range(top_row, H):
                self.put(c, r, STONE)

    def bridge(self, c0, c1, row):
        for c in range(c0, c1 + 1):
            self.put(c, row, LOGS)

    # --- objects (x: the centre; bottom: where it stands)
    def obj(self, cls, x, y, w, h, props=None):
        o = {'id': len(self.objects) + 1, 'name': '', 'type': cls, 'x': x, 'y': y, 'width': w, 'height': h,
             'rotation': 0, 'visible': True}
        if props:
            o['properties'] = [{'name': k, 'type': 'int' if isinstance(v, int) else 'float', 'value': v}
                               for k, v in props.items()]
        self.objects.append(o)

    def cannon(self, x, bottom=GROUND_Y, facing=1):
        self.obj('cannon', x - 32, bottom - 48, 64, 48, {'Cannon.facing': facing} if facing != 1 else None)

    def plank(self, x0, x1, bottom, material='wood'):
        """A plank (wood or glass) lying from x0 to x1, its underside at `bottom`. Returns its top."""
        self.obj(material, x0, bottom - WOOD_THICK, x1 - x0, WOOD_THICK)
        return bottom - WOOD_THICK

    def post(self, x, bottom, height, material='wood'):
        """A post (wood or glass) standing at x (its centre). Returns its top."""
        self.obj(material, x - WOOD_THICK // 2, bottom - height, WOOD_THICK, height)
        return bottom - height

    def tnt(self, x, bottom):
        """An explosive crate. Returns its top."""
        self.obj('tnt', x - CRATE // 2, bottom - CRATE, CRATE, CRATE)
        return bottom - CRATE

    def stone(self, x, bottom, w=48, h=48):
        self.obj('stone', x - w // 2, bottom - h, w, h)
        return bottom - h

    def crates(self, x, bottom, count):
        """A stack of crates. Returns the top of the stack."""
        for i in range(count):
            self.obj('crate', x - CRATE // 2, bottom - (i + 1) * CRATE, CRATE, CRATE)
        return bottom - count * CRATE

    def slime(self, x, bottom, armor=0):
        """A slime: armor 0 plain (one hard hit), 1 with a helmet (two), 2 a knight: helmet and shield (three)."""
        cls = ('slime', 'helmet_slime', 'knight_slime')[armor]
        self.obj(cls, x - SLIME_W // 2, bottom - SLIME_H, SLIME_W, SLIME_H)

    def hut(self, x, bottom, width, height, slime=0, walls='wood'):
        """Two posts (wood or glass) and a wooden roof, with a slime inside (its armor; None: empty). Returns the
        roof's top."""
        half = width // 2
        self.post(x - half + 20, bottom, height, walls)
        self.post(x + half - 20, bottom, height, walls)
        top = self.plank(x - half, x + half, bottom - height)
        if slime is not None:
            self.slime(x, bottom, slime)
        return top

    # --- output
    def save(self, number):
        tiles = [{'id': i, 'properties': [{'name': 'collides', 'type': 'bool', 'value': True}]} for i in range(4)]
        tiles[3]['objectgroup'] = {'type': 'objectgroup', 'name': '', 'draworder': 'index', 'id': 2, 'x': 0,
                                   'y': 0, 'opacity': 1, 'visible': True,
                                   'objects': [{'id': 1, 'name': '', 'type': '', 'x': 0, 'y': 3, 'width': 32,
                                                'height': 11, 'rotation': 0, 'visible': True}]}
        m = {
            'type': 'map', 'version': '1.10', 'tiledversion': '1.10.2', 'orientation': 'orthogonal',
            'renderorder': 'right-down', 'infinite': False, 'width': self.w, 'height': H,
            'tilewidth': T, 'tileheight': T, 'nextlayerid': 3, 'nextobjectid': len(self.objects) + 1,
            'properties': [{'name': 'title', 'type': 'string', 'value': self.title},
                           {'name': 'balls', 'type': 'int', 'value': self.balls}],
            'tilesets': [{'firstgid': 1, 'name': 'tiles', 'image': '../tiles.png', 'imagewidth': 256,
                          'imageheight': 64, 'tilewidth': T, 'tileheight': T, 'tilecount': 16, 'columns': 8,
                          'margin': 0, 'spacing': 0, 'tiles': tiles}],
            'layers': [
                {'id': 1, 'name': 'ground', 'type': 'tilelayer', 'width': self.w, 'height': H, 'x': 0, 'y': 0,
                 'opacity': 1, 'visible': True, 'data': self.tiles},
                {'id': 2, 'name': 'objects', 'type': 'objectgroup', 'x': 0, 'y': 0, 'opacity': 1,
                 'visible': True, 'draworder': 'topdown', 'objects': self.objects},
            ],
        }
        out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'assets', 'levels',
                           '%02d.tmj' % number)
        os.makedirs(os.path.dirname(out), exist_ok=True)
        with open(out, 'w') as f:
            json.dump(m, f, indent=1)
        print('wrote', os.path.normpath(out))


def level1():
    """Plain slimes only, close to the cannon: learn to aim and shoot."""
    lv = Level('Slime Hill', balls=4, width=36)
    lv.meadow(0, 35)
    lv.cannon(128)
    # A two-storey hut with a slime on each floor and a crate on the roof.
    roof = lv.hut(720, GROUND_Y, 200, 120)
    roof = lv.hut(720, roof, 160, 100)
    lv.crates(720, roof, 1)
    # A log bridge between two stone pillars, with a crate tower and a slime on top.
    lv.rock(29, 29, 17)
    lv.rock(34, 34, 17)
    lv.bridge(30, 33, 17)
    top = lv.crates(1024, 17 * T + 3, 2)    # (the logs' top is 3 pixels into their tile)
    lv.slime(1024, top)
    return lv


def level2():
    """A stone shelter and a crate bridge, plain slimes only: knock the roofs down on them."""
    lv = Level('Hideout', balls=6, width=40)
    lv.meadow(0, 39)
    lv.cannon(128)
    # A slime under a plank roof on stone walls, another in a hut on the roof.
    for x in (680, 800):
        lv.stone(x, lv.stone(x, GROUND_Y))
    roof = lv.plank(640, 840, GROUND_Y - 96)
    lv.slime(740, GROUND_Y)
    lv.hut(740, roof, 160, 90)
    # A slime on a plank over two crate stacks, and one hiding between them.
    for x in (1050, 1150):
        lv.crates(x, GROUND_Y, 2)
    top = lv.plank(1010, 1190, GROUND_Y - 96)
    lv.slime(1100, top)
    lv.slime(1100, GROUND_Y)
    return lv


def level3():
    """Glass breaks, TNT explodes. The TNT crates are too far apart to set each other off: each needs its own shot."""
    lv = Level('Boom Town', balls=4, width=44)
    lv.meadow(0, 43)
    lv.cannon(128)
    roof = lv.hut(560, GROUND_Y, 160, 100, walls='glass')   # a glass hut
    lv.crates(560, roof, 1)
    lv.tnt(760, GROUND_Y)                                    # TNT between the glass hut and a wooden one
    lv.hut(900, GROUND_Y, 140, 90)
    lv.tnt(1160, GROUND_Y)                                   # TNT by a two-storey hut, far from the first
    roof = lv.hut(1290, GROUND_Y, 160, 110)
    lv.slime(1290, roof)
    return lv


def level4():
    """Helmets: a slime with a helmet needs two hits. A TNT crate next to the keep helps."""
    lv = Level("Helmet Keep", balls=5, width=40)
    lv.meadow(0, 39)
    lv.cannon(128)
    roof = lv.hut(640, GROUND_Y, 180, 110, slime=1)        # a helmet slime on the ground floor,
    roof = lv.hut(640, roof, 140, 90)                      # a plain slime upstairs
    lv.crates(640, roof, 1)
    lv.tnt(790, GROUND_Y)
    top = lv.crates(1000, GROUND_Y, 3)                     # a plain slime on a crate tower
    lv.slime(1000, top)
    lv.hut(1120, GROUND_Y, 120, 80)                        # and a plain one in a little hut
    return lv


def level5():
    """The cannon is on the right this time: shoot left."""
    lv = Level('Backfire', balls=5, width=44)
    lv.meadow(0, 43)
    lv.cannon(44 * T - 128, facing=-1)
    top = lv.crates(360, GROUND_Y, 2)                      # a slime on two crates
    lv.slime(360, top)
    roof = lv.hut(560, GROUND_Y, 180, 110, slime=1)        # a helmet slime's hut with a slime on the roof
    lv.slime(560, roof)
    lv.tnt(700, GROUND_Y)
    roof = lv.hut(840, GROUND_Y, 140, 100, slime=1, walls='glass')
    lv.crates(840, roof, 1)
    return lv


def level6():
    """Knights (a helmet and a shield: three hits) appear. Stone never breaks: the bunker is opened with TNT."""
    lv = Level('Stone Bunker', balls=5, width=44)
    lv.meadow(0, 43)
    lv.cannon(128)
    for x in (680, 840):                                   # stone walls, two blocks high
        lv.stone(x, lv.stone(x, GROUND_Y))
    roof = lv.stone(760, GROUND_Y - 96, w=240, h=28)       # a stone slab on top
    lv.slime(760, GROUND_Y, armor=1)                       # a helmet slime inside
    lv.tnt(760, roof)                                      # TNT on the roof: its blast reaches inside
    lv.tnt(960, GROUND_Y)
    roof = lv.hut(1100, GROUND_Y, 160, 100, slime=2)       # a knight in a wooden tower, a slime on top
    roof = lv.hut(1100, roof, 120, 80, walls='glass')
    return lv


def level7():
    """A rock hill hides the buildings: shoot high, over it."""
    lv = Level('Over the Hill', balls=6, width=56)
    lv.meadow(0, 55)
    lv.cannon(128)
    lv.rock(17, 22, 15)                                    # the hill (6 tiles high)
    lv.rock(18, 21, 13)
    roof = lv.hut(900, GROUND_Y, 160, 100, slime=1)
    lv.crates(900, roof, 1)
    roof = lv.hut(1080, GROUND_Y, 140, 90, walls='glass')
    lv.crates(1080, roof, 1)
    for x in (1220, 1340):
        lv.tnt(x, GROUND_Y)
    roof = lv.hut(1480, GROUND_Y, 180, 110, slime=2)       # a knight, with a slime on the roof
    lv.slime(1480, roof)
    return lv


def level8():
    """The cannon stands on a high ledge. Slimes knocked into the pit are gone."""
    lv = Level('High Ground', balls=5, width=48)
    lv.rock(0, 6, 15)                                      # the ledge
    lv.meadow(7, 15)
    lv.meadow(20, 47)                                      # (columns 16 to 19: the pit)
    lv.cannon(128, bottom=15 * T)
    lv.hut(720, GROUND_Y, 120, 80, walls='glass')          # a slime by the pit's edge
    roof = lv.hut(900, GROUND_Y, 180, 110, slime=2)
    lv.crates(900, roof, 1)
    for x in (1040, 1160):
        lv.tnt(x, GROUND_Y)
    roof = lv.hut(1300, GROUND_Y, 160, 100, slime=1)
    lv.slime(1300, roof)
    return lv


def level9():
    """A three-storey fortress: stone below, wood, then glass, with TNT inside."""
    lv = Level('Fortress', balls=6, width=56)
    lv.meadow(0, 55)
    lv.cannon(128)
    lv.hut(700, GROUND_Y, 120, 80, slime=1)                # a guard house
    for x in (900, 1100):                                  # the stone base
        lv.stone(x, lv.stone(x, GROUND_Y))
    floor = lv.plank(860, 1140, GROUND_Y - 96)
    lv.slime(960, GROUND_Y, armor=2)                       # a knight and TNT downstairs
    lv.tnt(1040, GROUND_Y)
    roof = lv.hut(1000, floor, 240, 100, slime=1)          # a helmet slime on the wooden floor
    roof = lv.hut(1000, roof, 160, 80, walls='glass')      # a plain one in the glass top
    lv.crates(1000, roof, 1)
    top = lv.crates(1300, GROUND_Y, 3)                     # a knight on a crate tower
    lv.slime(1300, top, armor=2)
    return lv


def level10():
    """Everything together: the cannon on a ledge, a pit, two castles, TNT, and the knight king on top."""
    lv = Level('Slime King', balls=7, width=64)
    lv.rock(0, 5, 16)                                      # the ledge
    lv.meadow(6, 13)
    lv.meadow(17, 63)                                      # (columns 14 to 16: the pit)
    lv.cannon(112, bottom=16 * T)
    roof = lv.hut(760, GROUND_Y, 180, 110, slime=1)        # the first castle
    lv.hut(760, roof, 140, 90, slime=2, walls='glass')
    for x in (920, 1040):
        lv.tnt(x, GROUND_Y)
    for x in (1160, 1360):                                 # the king's castle: a stone base,
        lv.stone(x, lv.stone(x, GROUND_Y))
    floor = lv.plank(1120, 1400, GROUND_Y - 96)
    lv.slime(1230, GROUND_Y, armor=2)
    lv.slime(1300, GROUND_Y, armor=1)
    roof = lv.hut(1260, floor, 240, 110, slime=None)       # a hall with TNT and a slime in it,
    lv.tnt(1310, floor)
    lv.slime(1210, floor)
    lv.hut(1260, roof, 160, 90, slime=2)                   # and the king on top
    top = lv.crates(1600, GROUND_Y, 4)                     # a lookout on a crate tower
    lv.slime(1600, top, armor=1)
    return lv


if __name__ == '__main__':
    level1().save(1)
    level2().save(2)
    level3().save(3)
    level4().save(4)
    level5().save(5)
    level6().save(6)
    level7().save(7)
    level8().save(8)
    level9().save(9)
    level10().save(10)
