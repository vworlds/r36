#!/usr/bin/env python3
"""Draws the launcher icons (icon.png, 256x256) of the studio's demos and system entries. Needs Pillow: run
tools/make_icons.sh (in Docker). Each icon is drawn at 4x and shrunk, with rounded corners like the launcher's
cards. Hill Hopper's and Slime Smash's icons use Kenney's art (examples/platformer/art/kenney, CC0).
Draw only some: make_icons.py slime-smash platformer ..."""
import math
import os

from PIL import Image, ImageDraw, ImageFilter, ImageFont

STUDIO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
S = 1024          # drawing size (4x)
OUT = 256         # icon size
RADIUS = 92       # corner radius at 4x (the launcher's card roundness)


def font(size):
    return ImageFont.load_default(size=size)


def gradient(top, bottom):
    im = Image.new('RGBA', (S, S))
    d = ImageDraw.Draw(im)
    for y in range(S):
        t = y / (S - 1)
        d.line([(0, y), (S, y)], fill=tuple(round(a + (b - a) * t) for a, b in zip(top, bottom)) + (255,))
    return im


def save(im, rel):
    mask = Image.new('L', (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, S - 1, S - 1], RADIUS, fill=255)
    out = Image.new('RGBA', (S, S))
    out.paste(im, (0, 0), mask)
    out = out.resize((OUT, OUT), Image.LANCZOS)
    path = os.path.join(STUDIO, rel, 'icon.png')
    out.save(path)
    print('wrote', os.path.relpath(path, STUDIO))


def star_points(cx, cy, r, inner=0.45, turn=-90):
    pts = []
    for i in range(10):
        a = math.radians(turn + i * 36)
        rr = r if i % 2 == 0 else r * inner
        pts.append((cx + rr * math.cos(a), cy + rr * math.sin(a)))
    return pts


def glow(im, shape_fn, color, blur):
    layer = Image.new('RGBA', (S, S))
    shape_fn(ImageDraw.Draw(layer), color)
    im.alpha_composite(layer.filter(ImageFilter.GaussianBlur(blur)))


# ---------------------------------------------------------------------------------------------- Star Catcher
def stars_icon():
    im = gradient((18, 20, 60), (70, 34, 104))
    d = ImageDraw.Draw(im)
    for i in range(60):   # tiny background stars
        x, y = (i * 389) % S, (i * 211) % (S * 3 // 4)
        r = 3 + i % 3 * 2
        d.ellipse([x - r, y - r, x + r, y + r], fill=(255, 255, 255, 90 + i % 4 * 40))
    falling = [(300, 260, 110), (690, 170, 80), (560, 470, 95)]
    for x, y, r in falling:   # trails (soft streaks that fade upwards), glow, stars
        trail = Image.new('RGBA', (S, S))
        td = ImageDraw.Draw(trail)
        for k in range(24):
            t = k / 24
            w = r * 0.55 * (1 - t)
            yy = y - r * 0.3 - t * r * 2.6
            td.ellipse([x - w, yy - 14, x + w, yy + 14], fill=(255, 226, 120, round(150 * (1 - t))))
        im.alpha_composite(trail.filter(ImageFilter.GaussianBlur(10)))
        glow(im, lambda dd, c, x=x, y=y, r=r: dd.polygon(star_points(x, y, r * 1.2), fill=c), (255, 220, 80, 200), 30)
        d = ImageDraw.Draw(im)
        d.polygon(star_points(x, y, r), fill=(255, 216, 60), outline=(255, 250, 200), width=8)
    # the basket
    bx, by, bw, bh = 512, 800, 420, 200
    d.polygon([(bx - bw / 2, by - bh / 2), (bx + bw / 2, by - bh / 2), (bx + bw * 0.38, by + bh / 2),
               (bx - bw * 0.38, by + bh / 2)], fill=(176, 106, 48))
    for k in range(1, 4):   # weave
        yy = by - bh / 2 + k * bh / 4
        d.line([(bx - bw / 2 + k * 8, yy), (bx + bw / 2 - k * 8, yy)], fill=(122, 70, 30), width=12)
    for k in range(-3, 4):
        d.line([(bx + k * 52, by - bh / 2), (bx + k * 40, by + bh / 2)], fill=(122, 70, 30), width=10)
    d.rounded_rectangle([bx - bw / 2 - 20, by - bh / 2 - 34, bx + bw / 2 + 20, by - bh / 2 + 6], 18,
                        fill=(206, 138, 70))
    # a bomb
    cx, cy, r = 830, 560, 70
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(34, 34, 44))
    d.ellipse([cx - r * 0.55, cy - r * 0.6, cx - r * 0.1, cy - r * 0.2], fill=(110, 110, 130))
    d.line([(cx + 30, cy - 60), (cx + 60, cy - 110)], fill=(200, 170, 120), width=12)
    d.polygon(star_points(cx + 64, cy - 122, 30, 0.4), fill=(255, 140, 40))
    save(im, 'games/stars')


# ----------------------------------------------------------------------------------------------- Hill Hopper
def platformer_icon():
    kenney = os.path.join(STUDIO, 'examples/platformer/art/kenney')

    def k(name, scale):
        sp = Image.open(os.path.join(kenney, name + '.png')).convert('RGBA')
        return sp.resize((round(sp.width * scale), round(sp.height * scale)), Image.LANCZOS)

    im = gradient((110, 186, 244), (196, 232, 252))
    d = ImageDraw.Draw(im)
    for base, amp, col in ((700, 90, (150, 196, 222)), (790, 70, (104, 170, 112))):   # hills
        pts = [(0, S)] + [(x, base - amp * math.sin(x / S * math.pi * 1.6 + base)) for x in range(0, S + 16, 16)] + [(S, S)]
        d.polygon(pts, fill=col)
    im.alpha_composite(k('cloud1', 2.2), (90, 90))
    tile = 256
    for x in range(0, S, tile):
        im.alpha_composite(k('grassMid', tile / 70), (x, S - tile + 40))
    im.alpha_composite(k('boxAlt', 180 / 70), (700, S - tile + 40 - 180))
    for i, (x, y) in enumerate(((620, 300), (790, 230), (900, 380))):
        im.alpha_composite(k('coinGold', 2.6), (x - 91, y - 91))
    hero = k('p1_jump', 4.4)
    im.alpha_composite(hero, (150, 250))
    im.alpha_composite(k('slimeWalk1', 3.2), (40 + 560, S - tile + 40 - 90))
    save(im, 'examples/platformer')


# ------------------------------------------------------------------------------------------------ Slime Smash
def slime_smash_icon():
    game = os.path.join(STUDIO, 'examples/slime-smash/assets')
    sheet = Image.open(os.path.join(game, 'slime.png')).convert('RGBA')

    def frame(i, size):
        return sheet.crop((i * 64, 0, i * 64 + 64, 64)).resize((size, size), Image.LANCZOS)

    def wood(w, h, angle=0):
        name = 'wood.png' if w >= h else 'woodV.png'
        im = Image.open(os.path.join(game, name)).convert('RGBA').resize((w, h), Image.LANCZOS)
        return im.rotate(angle, resample=Image.BICUBIC, expand=True)

    im = gradient((110, 186, 244), (200, 234, 252))
    d = ImageDraw.Draw(im)
    d.rectangle([0, 860, S, S], fill=(214, 160, 100))                   # the ground
    d.rectangle([0, 840, S, 880], fill=(120, 200, 70))
    for img, at in ((wood(60, 380), (300, 470)), (wood(60, 330, -18), (690, 500)),     # the hut, falling apart
                    (wood(560, 64, 14), (260, 300))):
        im.alpha_composite(img, at)
    im.alpha_composite(frame(0, 420), (300, 845 - 420 * 47 // 64))      # a slime inside, its armor knocked off:
    helmet = frame(4, 300).rotate(-35, resample=Image.BICUBIC, expand=True)
    im.alpha_composite(helmet, (560, 60))                               # the helmet flying away,
    shield = frame(5, 280).rotate(25, resample=Image.BICUBIC, expand=True)
    im.alpha_composite(shield, (700, 520))                              # the shield tumbling
    for i in range(5):                                                  # the ball's trail
        r = 16 + i * 8
        cx, cy = 60 + i * 52, 250 + i * 20
        d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(255, 255, 255, 80 + i * 22))
    cx, cy, r = 330, 360, 80                                            # the cannonball, smashing in
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(40, 44, 56))
    d.ellipse([cx - 46, cy - 50, cx - 6, cy - 10], fill=(120, 128, 150))
    save(im, 'examples/slime-smash')


# ------------------------------------------------------------------------------------------------ Football 3D
def football_icon():
    im = gradient((30, 40, 80), (20, 90, 60))
    d = ImageDraw.Draw(im)
    # stands with fans
    d.rectangle([0, 0, S, 330], fill=(40, 44, 70))
    for row in range(6):
        for i in range(40):
            x = i * 27 + (row % 2) * 13
            y = 60 + row * 44
            col = [(230, 60, 60), (240, 240, 240), (60, 120, 230), (250, 200, 40)][(i * 7 + row * 3) % 4]
            d.ellipse([x, y, x + 20, y + 20], fill=col)
    # the pitch in perspective, with stripes
    top, bottom = 330, S
    for i in range(8):
        y0 = top + (bottom - top) * (i / 8) ** 1.3
        y1 = top + (bottom - top) * ((i + 1) / 8) ** 1.3
        d.rectangle([0, y0, S, y1], fill=(56, 150, 64) if i % 2 else (70, 172, 76))
    d.polygon([(260, top + 40), (764, top + 40), (1000, S + 200), (24, S + 200)], outline=(240, 250, 240), width=10)
    d.line([(0, 560), (S, 560)], fill=(240, 250, 240), width=10)
    d.ellipse([340, 520, 684, 600], outline=(240, 250, 240), width=10)
    # the ball
    cx, cy, r = 512, 740, 210
    d.ellipse([cx - r + 20, cy + r - 40, cx + r + 40, cy + r + 30], fill=(20, 60, 30, 140))   # shadow
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(250, 250, 250), outline=(40, 40, 40), width=10)
    pent = lambda x, y, rr, turn: [(x + rr * math.cos(math.radians(turn + i * 72)),
                                    y + rr * math.sin(math.radians(turn + i * 72))) for i in range(5)]
    d.polygon(pent(cx, cy, 70, -90), fill=(30, 30, 36))
    for i in range(5):   # the patches around, cut by the edge
        a = math.radians(-90 + 36 + i * 72)
        px, py = cx + 165 * math.cos(a), cy + 165 * math.sin(a)
        d.polygon(pent(px, py, 62, math.degrees(a) + 180), fill=(30, 30, 36))
        d.line([(cx + 70 * math.cos(a), cy + 70 * math.sin(a)), (px - 40 * math.cos(a), py - 40 * math.sin(a))],
               fill=(60, 60, 60), width=8)
    mask = Image.new('L', (S, S), 0)
    ImageDraw.Draw(mask).ellipse([cx - r, cy - r, cx + r, cy + r], fill=255)
    ball = im.copy()
    base = gradient((30, 40, 80), (20, 90, 60))   # redraw everything outside the ball from before the patches
    save_im = Image.composite(ball, im, mask)
    # shading
    shade = Image.new('RGBA', (S, S))
    ImageDraw.Draw(shade).ellipse([cx - r * 0.2, cy - r * 0.2, cx + r * 1.5, cy + r * 1.5], fill=(0, 0, 0, 70))
    shade = shade.filter(ImageFilter.GaussianBlur(60))
    shaded = save_im.copy()
    shaded.alpha_composite(shade)
    save_im = Image.composite(shaded, save_im, mask)
    del base
    save(save_im, 'examples/football')


# ------------------------------------------------------------------------------------------------ Button Test
def buttons_icon():
    im = gradient((44, 48, 70), (24, 26, 40))
    d = ImageDraw.Draw(im)
    d.ellipse([162, 162, 862, 862], fill=(236, 237, 241))
    # A right red, B bottom yellow, X top blue, Y left green: the R36's buttons
    faces = [('A', (1, 0), (226, 38, 52)), ('B', (0, 1), (240, 186, 20)), ('X', (0, -1), (34, 80, 222)),
             ('Y', (-1, 0), (40, 176, 72))]
    f = font(150)
    for label, (ox, oy), col in faces:
        cx, cy, r = 512 + ox * 215, 512 + oy * 215, 130
        lit = label == 'A'
        if lit:
            glow(im, lambda dd, c, cx=cx, cy=cy: dd.ellipse([cx - 190, cy - 190, cx + 190, cy + 190], fill=c),
                 (255, 240, 120, 220), 40)
            d = ImageDraw.Draw(im)
        d.ellipse([cx - r, cy - r + 18, cx + r, cy + r + 18], fill=(150, 152, 162))
        d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(255, 236, 110) if lit else (252, 252, 254),
                  outline=(150, 152, 162), width=8)
        d.text((cx, cy + 4), label, font=f, fill=(20, 20, 20) if lit else col, anchor='mm')
    save(im, 'examples/buttons')


# --------------------------------------------------------------------------------------------------- Sound board
def soundboard_icon():
    im = gradient((40, 46, 72), (20, 22, 34))
    d = ImageDraw.Draw(im)
    # a speaker with sound waves, over three option chips (one picked, in gold)
    d.polygon([(250, 400), (360, 400), (500, 270), (500, 690), (360, 560), (250, 560)], fill=(96, 214, 200))
    for k, r in enumerate((90, 170, 250)):
        d.arc([500 - r, 480 - r, 500 + r, 480 + r], -45, 45, fill=(236, 237, 241), width=34 - k * 4)
    for k in range(3):
        x = 232 + k * 200
        box = [x, 760, x + 160, 880]
        d.rounded_rectangle(box, 26, fill=(255, 200, 70) if k == 1 else (70, 76, 100),
                            outline=(255, 236, 160) if k == 1 else None, width=8)
        d.text((x + 80, 822), str(k + 1), font=font(90), fill=(22, 24, 34) if k == 1 else (236, 237, 241), anchor='mm')
    save(im, 'tools/soundboard')


# --------------------------------------------------------------------------------------------------- Terminal
def terminal_icon():
    im = gradient((60, 64, 80), (28, 30, 40))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([90, 150, 934, 874], 50, fill=(14, 18, 22), outline=(120, 126, 140), width=14)
    d.rounded_rectangle([90, 150, 934, 250], 50, fill=(70, 74, 90))
    d.rectangle([90, 200, 934, 250], fill=(70, 74, 90))
    for i, col in enumerate(((236, 90, 80), (240, 190, 60), (80, 200, 90))):
        d.ellipse([150 + i * 80, 175, 200 + i * 80, 225], fill=col)
    green = (90, 230, 120)
    f = font(120)
    d.text((150, 330), '$ r36 run', font=f, fill=(170, 200, 180))
    d.text((150, 560), '>', font=font(200), fill=green, anchor='ls')
    d.rectangle([310, 520, 420, 560], fill=green)   # the cursor, on the prompt's line
    save(im, 'console/system/terminal')


# ---------------------------------------------------------------------------------------------------- Options
def options_icon():
    im = gradient((92, 100, 126), (40, 44, 60))
    d = ImageDraw.Draw(im)
    cx, cy, teeth = S / 2, S / 2, 8

    def gear(r_out, r_in, hole, fill, dx=0, dy=0):   # a cogwheel: 8 teeth, a hole in the middle
        pts = []
        for i in range(teeth * 4):
            a = math.radians(i * 360 / (teeth * 4) - 90 + 360 / (teeth * 8))
            r = r_out if i % 4 in (1, 2) else r_in
            pts.append((cx + dx + r * math.cos(a), cy + dy + r * math.sin(a)))
        d.polygon(pts, fill=fill)
        d.ellipse([cx + dx - r_in * 0.86, cy + dy - r_in * 0.86, cx + dx + r_in * 0.86, cy + dy + r_in * 0.86], fill=fill)
        d.ellipse([cx + dx - hole, cy + dy - hole, cx + dx + hole, cy + dy + hole], fill=(0, 0, 0, 0))

    shadow = Image.new('RGBA', (S, S))
    sd = ImageDraw.Draw(shadow)
    d_keep, d = d, sd
    gear(380, 300, 0, (0, 0, 0, 110), 0, 24)
    d = d_keep
    im.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(18)))
    d = ImageDraw.Draw(im)
    gear(380, 300, 0, (226, 230, 240))
    gear(350, 270, 0, (196, 202, 218))
    d.ellipse([cx - 120, cy - 120, cx + 120, cy + 120], fill=(56, 62, 82))   # the hole, dark
    d.ellipse([cx - 120, cy - 120, cx + 120, cy + 120], outline=(150, 156, 176), width=14)
    save(im, 'options')


if __name__ == '__main__':
    import sys
    icons = {'stars': stars_icon, 'platformer': platformer_icon, 'slime-smash': slime_smash_icon, 'football': football_icon,
             'buttons': buttons_icon, 'terminal': terminal_icon, 'soundboard': soundboard_icon,
             'options': options_icon}
    for name in sys.argv[1:] or icons:
        icons[name]()
