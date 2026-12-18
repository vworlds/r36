#!/usr/bin/env python3
"""Draws the building pieces of Snails Vs Slugs in the flat style of Kenney's art, and the slug's and the snail's
sheets from Kenney's frames (art/kenney, CC0). Run art/make_assets.sh (Pillow, in Docker).

  assets/wood.png    a wooden plank, lying (stretched to any size by the game: planks and beams)
  assets/woodV.png   the same plank standing (posts)
  assets/stone.png   a stone block (stretched to any size)
  assets/glass.png   a glass pane (stretched to any size): it breaks easily
  assets/tnt.png     Kenney's explosive crate (boxExplosive)
  assets/slug.png    9 frames of 64x64: plain, helmet, knight (helmet and shield), squashed, the helmet and the
                     shield alone (pieces knocked off), then laughing: plain, helmet, knight. The slug's belly
                     on row 47; it looks left (the game turns it)
  assets/snail.png   2 frames of 96x72: grumpy, angry (red, steaming); it looks left; its foot on row 68
"""
import os

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
ASSETS = os.path.join(HERE, '..', 'assets')
WOOD, WOOD_DARK, WOOD_LIGHT, WOOD_LINE = (214, 150, 86), (150, 96, 48), (232, 178, 112), (120, 74, 36)
STONE, STONE_DARK, STONE_LIGHT = (160, 170, 182), (104, 112, 126), (196, 204, 214)


def plank(w, h):
    im = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([0, 0, w - 1, h - 1], 4, fill=WOOD_LINE)
    d.rounded_rectangle([2, 2, w - 3, h - 3], 3, fill=WOOD)
    d.rectangle([4, 3, w - 5, 5], fill=WOOD_LIGHT)                    # the light top edge
    for x0, x1, y in ((10, 50, h // 2), (64, 112, h // 2 + 3), (24, 80, h // 2 + 6)):   # the grain
        if y < h - 4:
            d.line([(x0, y), (min(x1, w - 10), y)], fill=WOOD_DARK, width=2)
    for x in (7, w - 8):                                               # nails
        d.ellipse([x - 2, h // 2 - 2, x + 2, h // 2 + 2], fill=(90, 90, 100))
    return im


def stone(s):
    im = Image.new('RGBA', (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([0, 0, s - 1, s - 1], 6, fill=STONE_DARK)
    d.rounded_rectangle([3, 3, s - 4, s - 4], 5, fill=STONE)
    d.rounded_rectangle([3, 3, s - 4, 9], 3, fill=STONE_LIGHT)
    for x0, y0, x1, y1 in ((14, 22, 30, 30), (36, 40, 50, 46), (12, 46, 22, 52)):   # cracks and spots
        d.line([(x0, y0), (x1, y1)], fill=STONE_DARK, width=2)
    return im


STEEL, STEEL_DARK, STEEL_LIGHT = (176, 186, 198), (92, 100, 116), (226, 232, 240)
FRAME, FEET = 64, 47                 # slug frames are 64x64; the slug's belly on row 47 (its collider's bottom)


def helmet():
    """A round steel helmet with a rim and a nose guard, 44x22."""
    im = Image.new('RGBA', (44, 22), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.pieslice([2, 1, 41, 38], 180, 360, fill=STEEL_DARK)
    d.pieslice([4, 3, 39, 36], 180, 360, fill=STEEL)
    d.pieslice([10, 6, 26, 22], 200, 280, fill=STEEL_LIGHT)          # the shine
    d.rounded_rectangle([0, 16, 43, 21], 3, fill=STEEL_DARK)          # the rim
    d.rectangle([20, 0, 23, 19], fill=STEEL_DARK)                     # the ridge
    for x in (6, 14, 30, 38):
        d.ellipse([x - 1, 17, x + 1, 19], fill=STEEL_LIGHT)           # rivets
    return im


def shield():
    im = Image.open(os.path.join(HERE, 'kenney', 'shieldSilver.png')).convert('RGBA')
    im = im.crop(im.getbbox())
    return im.resize((26, round(26 * im.height / im.width)), Image.LANCZOS)


def glass(s):
    im = Image.new('RGBA', (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([0, 0, s - 1, s - 1], 4, fill=(120, 170, 200, 255))
    d.rounded_rectangle([3, 3, s - 4, s - 4], 3, fill=(196, 232, 248, 200))
    d.polygon([(10, s - 10), (s - 22, 8), (s - 12, 8), (20, s - 10)], fill=(255, 255, 255, 170))   # the shine
    d.polygon([(28, s - 10), (s - 8, 20), (s - 8, 28), (34, s - 10)], fill=(255, 255, 255, 110))
    return im


SLUG_GREEN = ((58, 92, 34), (142, 196, 72))          # Kenney's pink worm, recoloured: darkest, lightest


def recolour(im, dark, light):
    """Keeps the picture's shading but in new colours: its darkest pixel becomes `dark`, its lightest `light`."""
    px = im.load()
    lums = [0.3 * r + 0.59 * g + 0.11 * b for r, g, b, a in im.getdata() if a]
    lo, hi = min(lums), max(lums)
    for y in range(im.height):
        for x in range(im.width):
            r, g, b, a = px[x, y]
            if not a:
                continue
            t = ((0.3 * r + 0.59 * g + 0.11 * b) - lo) / max(1, hi - lo)
            px[x, y] = tuple(round(dark[i] + (light[i] - dark[i]) * t) for i in range(3)) + (a,)
    return im


def slug_body(laughing=False):
    """The slug, 64x64, looking left: the worm's body (its body eye painted over), two eye stalks on its head,
    a frown or a laughing mouth."""
    k = os.path.join(HERE, 'kenney')
    worm = Image.open(os.path.join(k, 'worm.png')).convert('RGBA')
    d = ImageDraw.Draw(worm)
    d.ellipse([3, 7, 12, 16], fill=worm.getpixel((20, 12)))          # the worm's eye: slugs see from stalks
    worm = recolour(worm, *SLUG_GREEN).resize((54, 20), Image.LANCZOS)
    f = Image.new('RGBA', (FRAME, FRAME), (0, 0, 0, 0))
    bx, by = (FRAME - worm.width) // 2, FEET - worm.height
    d = ImageDraw.Draw(f)
    dark, light = SLUG_GREEN
    for base, tip in (((bx + 6, by + 4), (bx + 1, by - 12)), ((bx + 13, by + 3), (bx + 15, by - 13))):
        d.line([base, tip], fill=dark, width=4)                      # the stalks
        d.line([base, tip], fill=light, width=2)
    f.alpha_composite(worm, (bx, by))
    d = ImageDraw.Draw(f)
    for tx, ty in ((bx + 1, by - 12), (bx + 15, by - 13)):           # eyes on the stalk tips
        d.ellipse([tx - 4, ty - 4, tx + 4, ty + 4], fill=(255, 255, 255), outline=dark)
        if laughing:
            d.line([(tx - 3, ty + 1), (tx, ty - 2), (tx + 3, ty + 1)], fill=(30, 30, 30), width=2)   # ^ squint
        else:
            d.ellipse([tx - 3, ty - 1, tx + 1, ty + 3], fill=(30, 30, 30))                         # looking left
    if laughing:                                                     # a big open mouth with a tongue
        d.chord([bx + 1, by + 6, bx + 15, by + 19], 0, 180, fill=(90, 20, 30))
        d.chord([bx + 5, by + 13, bx + 12, by + 19], 180, 360, fill=(230, 100, 120))
    else:                                                            # a smug little smile
        d.arc([bx + 2, by + 6, bx + 12, by + 14], 20, 160, fill=dark, width=2)
    return f


def slug_sheet():
    """Frames: plain, helmet, knight, squashed, the helmet alone, the shield alone, laughing plain/helmet/knight."""
    k = os.path.join(HERE, 'kenney')
    hat = helmet().resize((32, 16), Image.LANCZOS)
    guard = shield().resize((20, round(20 * shield().height / shield().width)), Image.LANCZOS)
    hat_at = (5, FEET - 20 - 12)                                     # on its head (the stalks poke out)
    guard_at = (FRAME // 2 - guard.width // 2 + 4, FEET - guard.height + 2)   # on its side
    sheet = Image.new('RGBA', (FRAME * 9, FRAME), (0, 0, 0, 0))

    def armored(body, armor):
        f = body.copy()
        if armor >= 1:
            f.alpha_composite(hat, hat_at)
        if armor >= 2:
            f.alpha_composite(guard, guard_at)
        return f

    plain, laughing = slug_body(), slug_body(laughing=True)
    for armor in range(3):
        sheet.alpha_composite(armored(plain, armor), (armor * FRAME, 0))
        sheet.alpha_composite(armored(laughing, armor), ((6 + armor) * FRAME, 0))
    dead = recolour(Image.open(os.path.join(k, 'worm_dead.png')).convert('RGBA'), *SLUG_GREEN)
    dead = dead.resize((58, 12), Image.LANCZOS)
    sheet.alpha_composite(dead, (3 * FRAME + (FRAME - dead.width) // 2, FEET - dead.height))
    sheet.alpha_composite(hat, (4 * FRAME + (FRAME - hat.width) // 2, (FRAME - hat.height) // 2))
    sheet.alpha_composite(guard, (5 * FRAME + (FRAME - guard.width) // 2, (FRAME - guard.height) // 2))
    return sheet


SNAIL_W, SNAIL_H, SNAIL_FOOT = 96, 72, 68


def snail_sheet():
    """The snail who works the cannon, unhappy about the slugs: grumpy, and angry (red, steaming). Looks left."""
    k = os.path.join(HERE, 'kenney')
    sheet = Image.new('RGBA', (SNAIL_W * 2, SNAIL_H), (0, 0, 0, 0))
    for frame in range(2):
        snail = Image.open(os.path.join(k, 'snail.png')).convert('RGBA')
        snail = snail.resize((snail.width * 4, snail.height * 4), Image.NEAREST)   # draw the face at 4x
        if frame == 1:
            snail = recolour_body(snail)
        d = ImageDraw.Draw(snail)
        ink = (70, 50, 20)
        d.ellipse([22, 112, 50, 140], fill=(255, 255, 255), outline=ink, width=3)   # an eye where Kenney's spot is
        d.ellipse([24, 120, 38, 134], fill=(30, 30, 30))             # looking ahead (left)
        d.line([(16, 110), (54, 98)], fill=ink, width=8)             # a cross eyebrow, lower at the front
        d.arc([4, 140, 28, 158], 200, 340, fill=ink, width=5)        # a frown
        snail = snail.resize((snail.width * 3 // 8, snail.height * 3 // 8), Image.LANCZOS)   # 1.5x Kenney's
        f = Image.new('RGBA', (SNAIL_W, SNAIL_H), (0, 0, 0, 0))
        f.alpha_composite(snail, ((SNAIL_W - snail.width) // 2, SNAIL_FOOT - snail.height))
        if frame == 1:                                               # steam from its head
            d = ImageDraw.Draw(f)
            x0 = (SNAIL_W - snail.width) // 2
            for cx, cy, r in ((x0 + 4, 14, 5), (x0 + 12, 8, 6), (x0 + 20, 13, 4)):
                d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(255, 255, 255, 220))
        sheet.alpha_composite(f, (frame * SNAIL_W, 0))
    return sheet


def recolour_body(snail):
    """The snail's yellow body, turned red-orange (angry); the shell stays."""
    px = snail.load()
    for y in range(snail.height):
        for x in range(snail.width):
            r, g, b, a = px[x, y]
            if a and r > 180 and g > 120 and b < 80:                 # yellow
                px[x, y] = (240, max(0, g - 110), b, a)
            elif a and r > 150 and g > 110 and b < 40:               # the darker yellow (its eye's surround)
                px[x, y] = (200, max(0, g - 100), b, a)
    return snail


def main():
    os.makedirs(ASSETS, exist_ok=True)
    p = plank(128, 20)
    p.save(os.path.join(ASSETS, 'wood.png'))
    p.rotate(90, expand=True).save(os.path.join(ASSETS, 'woodV.png'))
    stone(64).save(os.path.join(ASSETS, 'stone.png'))
    glass(64).save(os.path.join(ASSETS, 'glass.png'))
    Image.open(os.path.join(HERE, 'kenney', 'boxExplosive.png')).convert('RGBA').save(os.path.join(ASSETS, 'tnt.png'))
    slug_sheet().save(os.path.join(ASSETS, 'slug.png'))
    snail_sheet().save(os.path.join(ASSETS, 'snail.png'))
    for name in ('wood.png', 'woodV.png', 'stone.png', 'glass.png', 'tnt.png', 'slug.png', 'snail.png'):
        print('wrote assets/' + name)


if __name__ == '__main__':
    main()
