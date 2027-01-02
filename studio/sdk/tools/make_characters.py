#!/usr/bin/env python3
"""Packs the character maker's art: sdk/characters/{parts.txt, rig.json, art/} -> sdk/characters/parts.png (one
texture with every piece, looking right) and sdk/src/character_{data,nodes,motion}.h (tables for character.c and
animations.c). Plain Python, no
packages. Run it after changing any of them, and commit the results."""
import json, math, os, struct, sys, zlib

SDK = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HOME = os.path.join(SDK, 'characters')
CLIP_FPS = 30   # the animations are sampled this often; character.c interpolates


# ---------------------------------------------------------------------------------------------- PNG (8-bit RGBA)

def read_png(path):
    d = open(path, 'rb').read()
    i, z = 8, b''
    while i < len(d):
        n, kind = struct.unpack('>I4s', d[i:i + 8])
        body = d[i + 8:i + 8 + n]
        i += 12 + n
        if kind == b'IHDR':
            w, h, bits, colour, _, _, interlace = struct.unpack('>IIBBBBB', body)
            if (bits, colour, interlace) != (8, 6, 0):
                sys.exit(f'{path}: must be an 8-bit RGBA PNG (convert it with: convert in.png -strip png32:out.png)')
        elif kind == b'IDAT':
            z += body
    raw, stride, rows, prev, k = zlib.decompress(z), w * 4, [], bytearray(w * 4), 0
    for _ in range(h):
        f, line = raw[k], bytearray(raw[k + 1:k + 1 + stride])
        k += 1 + stride
        for x in range(stride):
            a, up, ul = (line[x - 4] if x > 3 else 0), prev[x], (prev[x - 4] if x > 3 else 0)
            if f == 1: line[x] = (line[x] + a) & 255
            elif f == 2: line[x] = (line[x] + up) & 255
            elif f == 3: line[x] = (line[x] + (a + up) // 2) & 255
            elif f == 4:
                p = a + up - ul
                pa, pb, pc = abs(p - a), abs(p - up), abs(p - ul)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else up if pb <= pc else ul)) & 255
        rows.append([tuple(line[x * 4:x * 4 + 4]) for x in range(w)])
        prev = line
    return rows


def write_png(path, rows):
    chunk = lambda t, b: struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b))
    raw = b''.join(b'\0' + bytes(v for px in r for v in px) for r in rows)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', len(rows[0]), len(rows), 8, 6, 0, 0, 0))
                           + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


# -------------------------------------------------------------------------------------------------- the skeleton
# SPUM's nodes (rig.json) plus "Rider" (all of the person: lifted onto a mount) and a mount's own nodes.

rig = json.load(open(os.path.join(HOME, 'rig.json')))
nodes = [dict(name='Rider', x=0, y=0, angle=0)]
for n in rig['nodes']:
    if 'Shadow' in n['name']: continue
    nodes.append(dict(n, parent=n.get('parent') or 'Rider'))
SEAT = 13   # how far a mount lifts its rider
# (the head and neck are between the two hands: in front of the far one's weapon, behind the near one's)
MOUNT = [   # name, parent, x, y (right and down from the parent; the root is on the ground under the rider), order
    ('Mount', None, 0, 0, None),
    ('M_Rear', 'Mount', -7.5, -16, -80), ('M_Front', 'Mount', 5.5, -16.5, -78),
    ('M_Tail', 'Mount', -15, -21, -82), ('M_Neck', 'Mount', 11, -23, -145), ('M_Head', 'M_Neck', 6, -6, -144),
    ('M_FarHind', 'Mount', -9, -13, -86), ('M_FarHindFoot', 'M_FarHind', 0, 5.5, -87),
    ('M_FarFore', 'Mount', 10, -13, -86), ('M_FarForeFoot', 'M_FarFore', 0, 5.5, -87),
    ('M_NearHind', 'Mount', -12.5, -13, -75), ('M_NearHindFoot', 'M_NearHind', 0, 5.5, -76),
    ('M_NearFore', 'Mount', 6.5, -13, -75), ('M_NearForeFoot', 'M_NearFore', 0, 5.5, -76),
    ('M_Saddle', 'Mount', 0, -17, -70),
]
for name, parent, x, y, order in MOUNT:
    nodes.append(dict(name=name, parent=parent, x=x, y=y, angle=0, order=order))
index = {n['name']: i for i, n in enumerate(nodes)}


def mount_motion(clip, u):   # how a mount moves at u (0..1) of a clip: {(node, channel): change}
    turn = u * 2 * math.pi
    if clip == 'run':   # a gallop: the hind legs, then the fore legs, and the body rocks between them
        m = {('Mount', 'y'): -1.5 + 1.5 * math.cos(turn), ('Mount', 'angle'): 3 * math.sin(turn),
             ('Rider', 'y'): -1.5 + 1.5 * math.cos(turn - 0.5), ('M_Neck', 'angle'): -4 * math.sin(turn - 0.6),
             ('M_Tail', 'angle'): 35 + 10 * math.sin(turn)}
        for leg, late in (('M_NearHind', 0), ('M_FarHind', 0.7), ('M_NearFore', 2.6), ('M_FarFore', 3.3)):
            m[(leg, 'angle')] = -38 * math.sin(turn - late)
            m[(leg + 'Foot', 'angle')] = 25 + 25 * math.cos(turn - late)
        return m
    return {('M_Neck', 'angle'): 1.5 * math.sin(turn), ('M_Tail', 'angle'): 5 * math.sin(turn)}


def hermite(keys, t):
    if t <= keys[0][0]: return keys[0][1]
    for (t0, v0, _, o0), (t1, v1, i1, _) in zip(keys, keys[1:]):
        if t <= t1:
            d = t1 - t0
            u = (t - t0) / d
            return ((2 * u ** 3 - 3 * u ** 2 + 1) * v0 + (u ** 3 - 2 * u ** 2 + u) * d * o0
                    + (3 * u ** 2 - 2 * u ** 3) * v1 + (u ** 3 - u ** 2) * d * i1)
    return keys[-1][1]


# The joints animation files name (animations.json, and games' own): node, channel, sign. In the files turns are degrees and
# distances art pixels from how it stands; forward, up and leaning forward are positive. (The eyes: 1 open, 0 shut.)
JOINTS = {
    'whole_lean': ('Root', 'angle', 1), 'whole_forward': ('Root', 'x', 1), 'whole_lift': ('Root', 'y', -1),
    'body_lean': ('P_Body', 'angle', 1), 'body_forward': ('P_Body', 'x', 1), 'body_lift': ('P_Body', 'y', -1),
    'head_lean': ('P_Head', 'angle', 1), 'head_forward': ('P_Head', 'x', 1), 'head_lift': ('P_Head', 'y', -1),
    'near_arm': ('P_LArm', 'angle', -1), 'near_arm_forward': ('P_LArm', 'x', 1), 'near_arm_lift': ('P_LArm', 'y', -1),
    'far_arm': ('P_RArm', 'angle', -1), 'far_arm_forward': ('P_RArm', 'x', 1), 'far_arm_lift': ('P_RArm', 'y', -1),
    'near_foot': ('P_LFoot', 'angle', -1), 'near_foot_forward': ('P_LFoot', 'x', 1), 'near_foot_lift': ('P_LFoot', 'y', -1),
    'far_foot': ('P_RFoot', 'angle', -1), 'far_foot_forward': ('P_RFoot', 'x', 1), 'far_foot_lift': ('P_RFoot', 'y', -1),
    'cape': ('Back', 'angle', 1), 'eyes': (('6_L_Eye', '6_R_Eye'), 'sy', 1),
}

CHANNELS = ['x', 'y', 'angle', 'sx', 'sy']
clips, tracks, values = [], [], []
for name, clip in rig['clips'].items():
    steps = max(1, round(clip['seconds'] * CLIP_FPS))
    first = len(tracks)
    times = [clip['seconds'] * i / steps for i in range(steps + 1)]
    for tr in clip['tracks']:
        if 'Shadow' in tr['node']: continue
        tracks.append((index[tr['node']], CHANNELS.index(tr['channel']), len(values)))
        values += [hermite(tr['keys'], t) for t in times]
    for node, channel in mount_motion(name, 0):
        base = nodes[index[node]].get(channel, 0)
        tracks.append((index[node], CHANNELS.index(channel), len(values)))
        values += [base + mount_motion(name, i / steps)[(node, channel)] for i in range(steps + 1)]
    clips.append((name, clip['seconds'], steps, clip['loop'], first, len(tracks) - first))

# ------------------------------------------------------------------------------------------------ parts -> pieces
# A piece is a rectangle of a picture on a "spot": a node, its place in the drawing order and the colour it takes.

SPOTS = {   # name: (node, order, tint); most orders are SPUM's
    'back': ('Back', -1000, 0), 'body': ('Body', 0, 'SKIN'), 'head': ('5_Head', 50, 'SKIN'),
    'far_arm': ('-20_R_Arm', -200, 'SKIN'), 'near_arm': ('20_L_Arm', 200, 'SKIN'),
    'far_foot': ('_10R_Foot', -100 + 1, 'SKIN'), 'near_foot': ('_5L_Foot', -50, 'SKIN'),
    'shirt': ('ClothBody', 10, 0), 'far_sleeve': ('-19_RCArm', -190, 0), 'near_sleeve': ('21_LCArm', 210, 0),
    'armor': ('BodyArmor', 20, 0), 'far_shoulder': ('-15_R_Shoulder', -160, 0), 'near_shoulder': ('25_L_Shoulder', 250, 0),
    'far_leg': ('_9R_Cloth', -90, 0), 'near_leg': ('_4L_Cloth', -40, 0),
    'far_eye': ('6_R_Eye', 60, 0), 'near_eye': ('6_L_Eye', 60, 0),
    'far_iris': ('6_R_Eye', 61, 'EYES'), 'near_iris': ('6_L_Eye', 61, 'EYES'),
    'skirt': ('ClothBody', 5, 0), 'collar': ('BodyArmor', 260, 0),
    'hair_behind': ('10_Hair', -120, 'HAIR'), 'helmet_behind': ('11_Helmet1', -130, 0),
    'beard': ('6_FaceHair', 55, 'HAIR'), 'hair': ('10_Hair', 100, 'HAIR'), 'helmet': ('11_Helmet1', 110, 0),
    'hand': ('R_Weapon', -150, 0), 'hand_shield': ('R_Shield', -210, 0),
    'other_hand': ('L_Weapon', 150, 0), 'other_hand_shield': ('L_Shield', 251, 0),
}
for name, _, _, _, order in MOUNT:
    if order is not None: SPOTS[name] = (name, order, 0)
spot_index = {s: i for i, s in enumerate(SPOTS)}

pieces, parts, arts = [], [], []


def piece(picture, x, y, w, h, px, py, spot):   # px, py: the pivot, in the picture
    rows = [[picture[j][i] if 0 <= j < len(picture) and 0 <= i < len(picture[0]) else (0, 0, 0, 0)
             for i in range(x, x + w)] for j in range(y, y + h)]
    solid = [(i, j) for j in range(h) for i in range(w) if rows[j][i][3]]
    if not solid: return
    x0, x1 = min(i for i, _ in solid), max(i for i, _ in solid) + 1
    y0, y1 = min(j for _, j in solid), max(j for _, j in solid) + 1
    art = tuple(tuple(reversed(r[x0:x1])) for r in rows[y0:y1])   # mirrored: characters look right
    pieces.append((art, x + x1 - px, py - y - y0, spot))
    arts.append(art)


def shift(picture, at, size=32):   # the picture on a size x size sheet
    return [[picture[j - at[1]][i - at[0]] if 0 <= j - at[1] < len(picture) and 0 <= i - at[0] < len(picture[0])
             else (0, 0, 0, 0) for i in range(-8, size + 8)] for j in range(size)]


def hair_grey(p):   # hair takes the character's colour: greys only, and shadows light enough to still show it
    v = (p[0] * 299 + p[1] * 587 + p[2] * 114) / 1000
    v = v if v < 30 else 255 * (0.35 + 0.65 * v / 255)
    return (round(v),) * 3 + (p[3],)


def add_pieces(slot, picture, opt):
    w, h = len(picture[0]), len(picture)
    at = tuple(int(v) for v in opt.get('at', '0,0').split(','))
    px, py = (float(v) for v in opt.get('pivot', f'{w / 2},{h / 2}').split(','))
    if slot in ('shirt', 'armor'):
        s = shift(picture, at)   # (8 columns of margin on both sides)
        far, near = ('far_sleeve', 'near_sleeve') if slot == 'shirt' else ('far_shoulder', 'near_shoulder')
        side = 6.5 if slot == 'shirt' else 5.5
        body = [i for i in range(9, 24) if any(r[i + 8][3] for r in s)]   # some bodies are wider than 10..22
        left = right = None
        for i in range(9, 11): left = i if left is None and not any(r[i + 7][3] for r in s) else left
        for i in range(21, 25): right = i if right is None and not any(r[i + 8][3] for r in s) else right
        left, right = left if left is not None else 10, right if right is not None else 22
        piece(s, 0, 0, left + 8, 32, side + 8, 13.5, far)
        piece(s, left + 8, 0, right - left, 32, 24, 16, slot)
        piece(s, right + 8, 0, 48 - right - 8, 32, 32 - side + 8, 13.5, near)
    elif slot == 'pants':
        s = shift(picture, at)
        piece(s, 0, 0, 24, 32, 20, 16.5, 'far_leg')
        piece(s, 24, 0, 24, 32, 28, 16.5, 'near_leg')
    elif slot == 'eyes':
        # tall pictures have two parts: the eye, and under it the iris, which takes the eyes' colour
        gap = next((j for j in range(h) if not any(p[3] for p in picture[j])), h)
        iris = [j for j in range(gap, h) if any(p[3] for p in picture[j])]
        whites = [j for j in range(gap) if any(p[3] and p[0] > 60 for p in picture[j])]
        for side in ('far', 'near'):
            if iris:
                piece(picture, 0, 0, w, gap, 1.5, gap / 2, side + '_eye')
                piece(picture, 0, iris[0], w, len(iris), 1.5, iris[0] + gap / 2 - (whites[-1] + 1 - len(iris)), side + '_iris')
            else:
                piece(picture, 0, 0, w, h, w / 2, h / 2, side + '_iris')
    elif slot == 'hand':   # a part for either hand: character.c picks the spot
        piece(picture, 0, 0, w, h, px, py, 'hand_shield' if 'shield' in opt else 'hand')
    elif slot == 'mount':
        for spots, (x, y, pw, ph), (gx, gy) in (
                (['M_Rear'], (42, 30, 17, 12), (8.5, 6)), (['M_Front'], (22, 29, 17, 13), (8.5, 6.5)),
                (['M_Tail'], (11, 29, 10, 13), (2.5, 1)), (['M_Neck'], (22, 16, 10, 10), (6, 8)),
                (['M_Head'], (3, 12, 17, 15), (12, 11)),
                (['M_NearHind', 'M_NearFore'], (37, 10, 7, 6), (3.5, 1)),
                (['M_NearHindFoot', 'M_NearForeFoot'], (37, 18, 6, 8), (3, 1)),
                (['M_FarHind', 'M_FarFore'], (48, 10, 6, 6), (3, 1)),
                (['M_FarHindFoot', 'M_FarForeFoot'], (48, 18, 6, 8), (3, 1)),
                (['M_Saddle'], (23, 44, 15, 14), (7.5, 7))):
            for spot in spots: piece(picture, x, y, pw, ph, x + gx, y + gy, spot)
    elif slot == 'body':
        body_pieces(picture)
    else:
        piece(picture, 0, 0, w, h, px, py, slot)


EXTRAS = {'behind': ('hair', 'helmet'), 'skirt': ('pants',), 'collar': ('back',), 'open': ('helmet',)}


def add_extras(slot, opt):   # the second picture some parts have, in another place of the drawing order
    for extra, spot in (('behind', slot + '_behind'), ('skirt', 'skirt'), ('collar', 'collar')):
        if extra not in opt: continue
        rows = read_png(os.path.join(HOME, 'art', opt[extra] + '.png'))
        if slot == 'hair': rows = [[hair_grey(p) for p in r] for r in rows]
        px, py = (float(v) for v in opt['pivot'].split(',')) if extra == 'behind' else (16, 16)
        piece(rows, 0, 0, len(rows[0]), len(rows), px, py, spot)


def add_part(name, slot, kind, add, labels=''):
    first = len(pieces)
    add()
    if len(pieces) == first: sys.exit(f'{name}: empty picture')
    parts.append((name, slot, kind, first, len(pieces) - first, labels))


def body_pieces(picture):
    """A body's sheet, laid out like art/spum/Human_1.png (a head may use the free columns on its right, say for ears). It is
    stored divided by the usual skin colour, which gives its own colours back when it is drawn; other skins shift them."""
    skin = (255, 238, 197)
    white = [[tuple(min(255, round(c * 255 / s)) for c, s in zip(p[:3], skin)) + (p[3],) for p in r] for r in picture]
    for spot, x, y, w, h, px, py in (('head', 0, 0, 21, 15, 8.5, 7.5), ('body', 2, 15, 12, 10, 8, 20),
                                     ('far_arm', 15, 16, 6, 7, 18, 19.5), ('far_foot', 3, 24, 4, 7, 5, 27.5),
                                     ('near_foot', 9, 24, 4, 7, 11, 27.5), ('near_arm', 15, 24, 6, 7, 18, 27.5)):
        piece(white, x, y, w, h, px, py, spot)


SLOTS = ['eyes', 'hair', 'beard', 'shirt', 'pants', 'armor', 'helmet', 'back', 'hand', 'other_hand', 'mount', 'body']
slot, names = None, set()
for number, line in enumerate(open(os.path.join(HOME, 'parts.txt')), 1):
    words = line.split('#')[0].split()
    if not words: continue
    if words[0].startswith('['):
        slot = words[0].strip('[]')
        if slot not in SLOTS: sys.exit(f'parts.txt:{number}: no slot {slot}')
        continue
    name, picture = words[:2]
    if name in names: sys.exit(f'parts.txt:{number}: {name} is there twice')
    names.add(name)
    opt = dict((w.split('=') + [''])[:2] for w in words[2:])
    for extra, slots in EXTRAS.items():
        if extra in opt and slot not in slots: sys.exit(f'parts.txt:{number}: {extra} is for {" and ".join(slots)}')
    rows = read_png(os.path.join(HOME, 'art', picture + '.png'))
    if slot in ('hair', 'beard'): rows = [[hair_grey(p) for p in r] for r in rows]
    kind = 1 if 'shield' in opt else 2 if 'bow' in opt else 3 if 'magic' in opt else 4 if 'open' in opt else 0
    add_part(name, SLOTS.index(slot), kind, lambda: (add_pieces(slot, rows, opt), add_extras(slot, opt)),
             ' '.join(opt.get('labels', '').split(',')))
add_part('body', 255, 0, lambda: body_pieces(read_png(os.path.join(HOME, 'art/spum/Human_1.png'))))   # the person

# ------------------------------------------------------------------------------------------------------ the atlas

WIDTH = 256
place, x, y, shelf = {}, 1, 1, 0
for art in sorted(set(arts), key=lambda a: (-len(a), -len(a[0]), a)):
    w, h = len(art[0]), len(art)
    if x + w + 1 > WIDTH: x, y, shelf = 1, y + shelf + 1, 0
    place[art] = (x, y)
    x, shelf = x + w + 1, max(shelf, h)
height = y + shelf + 1
atlas = [[(0, 0, 0, 0)] * WIDTH for _ in range(height)]
for art, (ax, ay) in place.items():
    for j, r in enumerate(art): atlas[ay + j][ax:ax + len(r)] = r
write_png(os.path.join(HOME, 'parts.png'), atlas)

num = lambda v: f'{round(v, 3):g}'
out = ['// Generated by sdk/tools/make_characters.py from sdk/characters: do not edit. The skeleton and the animations are',
       "// SPUM's (MIT, see sdk/characters/CREDITS.md). Included by character.c only.", '',
       '#include "character_nodes.h"', f'#define CHAR_SEAT {SEAT}']
nodes_h = ['// Generated by sdk/tools/make_characters.py: do not edit.', '#pragma once', f'#define CHAR_NODES {len(nodes)}',
       f'#define CHAR_MOUNT_NODE {index["Mount"]}   // it and all after it are a mount\'s',
       f'#define CHAR_ROOT_NODE {index["Root"]}   // its y is the jump of the "skill" animations', '']
out += ['', 'enum { TINT_NONE, TINT_SKIN, TINT_HAIR, TINT_EYES };', 'enum { KIND_PLAIN, KIND_SHIELD, KIND_BOW, KIND_MAGIC, KIND_OPEN };',
       'enum { ' + ', '.join('SPOT_' + s.upper() for s in SPOTS) + ' };', '',
       'static const struct { signed char parent; float x, y, angle; } NODES[] = {']
out += [f'    {{{index[n["parent"]] if n.get("parent") else -1}, {num(n["x"])}, {num(n["y"])}, {num(n["angle"])}}},   // {n["name"]}' for n in nodes]
out += ['};', '', 'static const struct { unsigned char node; short order; unsigned char tint; } SPOTS[] = {']
out += [f'    {{{index[n]}, {o}, {"TINT_" + t if t else "TINT_NONE"}}},   // {s}' for s, (n, o, t) in SPOTS.items()]
out += ['};', '', '// where a piece is in parts.png, and its pivot from its top left',
        'static const Piece PIECES[] = {']
out += [f'    {{{place[a][0]}, {place[a][1]}, {len(a[0])}, {len(a)}, {num(px)}, {num(py)}, {spot_index[s]}}},' for a, px, py, s in pieces]
out += ['};', '', 'static const Part PARTS[] = {']
out += [f'    {{"{n}", {s}, {k}, {f}, {c}, "{l}"}},' for n, s, k, f, c, l in parts]
out += ['};', '#define CHAR_PARTS ((int)(sizeof PARTS / sizeof PARTS[0]) - 1)   // without the last one, the body',
        '#define CHAR_PIECES ((int)(sizeof PIECES / sizeof PIECES[0]))', f'#define CHAR_ATLAS_W {WIDTH}', f'#define CHAR_ATLAS_H {height}', '']
parts_h, out = out, ['// Generated by sdk/tools/make_characters.py from sdk/characters/rig.json: do not edit. SPUM\'s animations (MIT, see',
        '// sdk/characters/CREDITS.md) and the joints animation files name. Included by animations.c only.', '',
        'static const struct { const char *name; unsigned char node, channel; signed char sign; float rest, standing; } JOINTS[] = {']
for j, (where, channel, sign) in JOINTS.items():
    for node in where if isinstance(where, tuple) else (where,):
        n, scale = nodes[index[node]], channel in ('sx', 'sy')
        out.append(f'    {{"{j}", {index[node]}, {CHANNELS.index(channel)}, {sign}, {num(1 if scale else n[channel])}, {1 if scale else 0}}},')
out += ['};', '#define JOINT_COUNT ((int)(sizeof JOINTS / sizeof JOINTS[0]))', '',
        '// channel: 0 x, 1 y, 2 angle, 3 scale x, 4 scale y; its steps + 1 values start at VALUES[first]',
        'static const Track TRACKS[] = {']
out += [f'    {{{n}, {c}, {v}}},' for n, c, v in tracks]
out += ['};', '', 'static const struct { const char *name; float seconds; int steps; bool loop; short firstTrack, tracks; } CLIPS[] = {']
out += [f'    {{"{n}", {num(s)}, {st}, {"true" if lo else "false"}, {f}, {c}}},' for n, s, st, lo, f, c in clips]
out += ['};', '#define SPUM_CLIPS ((int)(sizeof CLIPS / sizeof CLIPS[0]))', '', 'static const float VALUES[] = {']
line = '   '
for v in values:
    if len(line) > 112: out.append(line); line = '   '
    line += ' ' + num(v) + ','
out += [line, '};', '']
assert len(values) < 32768
for file, lines in (('character_data.h', parts_h), ('character_nodes.h', nodes_h), ('character_motion.h', out)):
    open(os.path.join(SDK, 'src', file), 'w').write('\n'.join(lines).rstrip() + '\n')
print(f'{len(parts) - 1} parts, {len(pieces)} pieces, a {WIDTH}x{height} atlas, {len(values)} animation values')
