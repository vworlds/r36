#!/usr/bin/env python3
"""Draws the building pieces of Slime Smash in the flat style of Kenney's art, and the slime's sheet from
Kenney's frames (art/kenney, CC0). Run art/make_assets.sh (Pillow, in Docker).

  assets/wood.png    a wooden plank, lying (stretched to any size by the game: planks and beams)
  assets/woodV.png   the same plank standing (posts)
  assets/stone.png   a stone block (stretched to any size)
  assets/glass.png   a glass pane (stretched to any size): it breaks easily
  assets/tnt.png     Kenney's explosive crate (boxExplosive)
  assets/slime.png   6 frames of 64x64: plain, helmet, knight (helmet and shield), squashed, then the helmet
                     and the shield alone (pieces knocked off); the slime's feet on row 47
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
FRAME, FEET = 64, 47                 # slime frames are 64x64; the slime's feet on row 47 (its collider's bottom)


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


def slime_sheet():
    """Frames: plain, with a helmet, with a helmet and a shield (a knight), squashed, the helmet alone, the shield alone."""
    k = os.path.join(HERE, 'kenney')
    body = Image.open(os.path.join(k, 'slimeGreen.png')).convert('RGBA')
    squashed = Image.open(os.path.join(k, 'slimeGreen_squashed.png')).convert('RGBA')
    hat, guard = helmet(), shield()
    sheet = Image.new('RGBA', (FRAME * 6, FRAME), (0, 0, 0, 0))
    bx, by = (FRAME - body.width) // 2, FEET - body.height             # where the body sits in a frame
    hat_at = (bx + (body.width - hat.width) // 2, by - 10)
    guard_at = (FRAME - guard.width, FEET - guard.height + 2)        # at its side (slimes look left)
    for i in range(3):
        f = Image.new('RGBA', (FRAME, FRAME), (0, 0, 0, 0))
        f.alpha_composite(body, (bx, by))
        if i >= 1:
            f.alpha_composite(hat, hat_at)
        if i >= 2:
            f.alpha_composite(guard, guard_at)
        sheet.alpha_composite(f, (i * FRAME, 0))
    sheet.alpha_composite(squashed, (3 * FRAME + (FRAME - squashed.width) // 2, FEET - squashed.height))
    sheet.alpha_composite(hat, (4 * FRAME + (FRAME - hat.width) // 2, (FRAME - hat.height) // 2))
    sheet.alpha_composite(guard, (5 * FRAME + (FRAME - guard.width) // 2, (FRAME - guard.height) // 2))
    return sheet


def main():
    os.makedirs(ASSETS, exist_ok=True)
    p = plank(128, 20)
    p.save(os.path.join(ASSETS, 'wood.png'))
    p.rotate(90, expand=True).save(os.path.join(ASSETS, 'woodV.png'))
    stone(64).save(os.path.join(ASSETS, 'stone.png'))
    glass(64).save(os.path.join(ASSETS, 'glass.png'))
    Image.open(os.path.join(HERE, 'kenney', 'boxExplosive.png')).convert('RGBA').save(os.path.join(ASSETS, 'tnt.png'))
    slime_sheet().save(os.path.join(ASSETS, 'slime.png'))
    for name in ('wood.png', 'woodV.png', 'stone.png', 'glass.png', 'tnt.png', 'slime.png'):
        print('wrote assets/' + name)


if __name__ == '__main__':
    main()
