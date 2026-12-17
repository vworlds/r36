#!/usr/bin/env python3
# Writes assets/level.tmj, the Tiled map of Crate Tumble (open it in Tiled to change it by hand instead).
# Tiles are those of assets/tiles.png (Kenney's Platformer Art, CC0; the same sheet as Hill Hopper's):
# 0 grassMid, 1 grassCenter, 2 stoneMid, 3 bridgeLogs (ids; a map stores id + 1). All four are solid
# (`collides`). The logs fill only rows 3 to 13 of their tile, so their tile has a collision shape (drawn in
# Tiled's tile collision editor): a rectangle there. The others collide as whole squares.
import json, os

W, H, T = 32, 24, 32
GRASS_TOP, GRASS, STONE, LOGS = 1, 2, 3, 4    # map numbers (id + 1)

ground = [0] * (W * H)
def put(c, r, tile):
    ground[r * W + c] = tile
for c in range(0, 13):                       # the meadow the cannon stands on (left)
    put(c, 21, GRASS_TOP)
    for r in (22, 23):
        put(c, r, GRASS)
for c in range(18, 26):                      # the stone cliff the tower stands on (right), pits on both sides
    for r in range(15, 24):
        put(c, r, STONE)

for c in range(7, 11):                       # a log bridge in the air: shots can bounce off it or pass under
    put(c, 13, LOGS)

objects = [{'id': 1, 'name': 'cannon', 'type': 'cannon', 'x': 64, 'y': 624, 'width': 64, 'height': 48,
            'rotation': 0, 'visible': True}]
size = 48                                    # crates: 4 columns of 4, standing on the cliff (its top: y = 480)
for col in range(4):
    for row in range(4):
        objects.append({'id': len(objects) + 1, 'name': '', 'type': 'crate',
                        'x': 600 + col * size, 'y': 480 - (row + 1) * size, 'width': size, 'height': size,
                        'rotation': 0, 'visible': True})

tiles = [{'id': i, 'properties': [{'name': 'collides', 'type': 'bool', 'value': True}]} for i in (0, 1, 2, 3)]
tiles[3]['objectgroup'] = {'type': 'objectgroup', 'name': '', 'draworder': 'index', 'id': 2, 'x': 0, 'y': 0,
                           'opacity': 1, 'visible': True,
                           'objects': [{'id': 1, 'name': '', 'type': '', 'x': 0, 'y': 3, 'width': 32, 'height': 11,
                                        'rotation': 0, 'visible': True}]}
level = {
    'type': 'map', 'version': '1.10', 'tiledversion': '1.10.2', 'orientation': 'orthogonal',
    'renderorder': 'right-down', 'infinite': False, 'width': W, 'height': H, 'tilewidth': T, 'tileheight': T,
    'nextlayerid': 3, 'nextobjectid': len(objects) + 1, 'properties': [],
    'tilesets': [{'firstgid': 1, 'name': 'tiles', 'image': 'tiles.png', 'imagewidth': 256, 'imageheight': 64,
                  'tilewidth': T, 'tileheight': T, 'tilecount': 16, 'columns': 8, 'margin': 0, 'spacing': 0,
                  'tiles': tiles}],
    'layers': [
        {'id': 1, 'name': 'ground', 'type': 'tilelayer', 'width': W, 'height': H, 'x': 0, 'y': 0,
         'opacity': 1, 'visible': True, 'data': ground},
        {'id': 2, 'name': 'objects', 'type': 'objectgroup', 'x': 0, 'y': 0, 'opacity': 1, 'visible': True,
         'draworder': 'topdown', 'objects': objects},
    ],
}
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'assets', 'level.tmj')
with open(out, 'w') as f:
    json.dump(level, f, indent=1)
print('wrote', os.path.normpath(out))
