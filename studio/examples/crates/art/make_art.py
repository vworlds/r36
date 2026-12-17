#!/usr/bin/env python3
"""Draws the building pieces of Crate Tumble in the flat style of Kenney's art, and the slime's sheet from
Kenney's frames (art/kenney, CC0). Run art/make_assets.sh (Pillow, in Docker).

  assets/wood.png    a wooden plank, lying (stretched to any size by the game: planks and beams)
  assets/woodV.png   the same plank standing (posts)
  assets/stone.png   a stone block (stretched to any size)
  assets/slime.png   3 frames of 60x40: fine, hurt, squashed (the slime's feet on row 35)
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


def slime_sheet():
    k = os.path.join(HERE, 'kenney')
    sheet = Image.new('RGBA', (180, 40), (0, 0, 0, 0))
    for i, name in enumerate(('slimeGreen', 'slimeGreen_hit', 'slimeGreen_squashed')):
        im = Image.open(os.path.join(k, name + '.png')).convert('RGBA')
        if name.endswith('_hit'):   # Kenney's hit frame is white: tint it a pale, hurt green
            px = im.load()
            for y in range(im.height):
                for x in range(im.width):
                    r, g, b, a = px[x, y]
                    px[x, y] = (min(255, r * 220 // 255 + 20), min(255, g), min(255, b * 170 // 255), a)
        sheet.alpha_composite(im, (i * 60 + (60 - im.width) // 2, 35 - im.height))
    return sheet


def main():
    os.makedirs(ASSETS, exist_ok=True)
    p = plank(128, 20)
    p.save(os.path.join(ASSETS, 'wood.png'))
    p.rotate(90, expand=True).save(os.path.join(ASSETS, 'woodV.png'))
    stone(64).save(os.path.join(ASSETS, 'stone.png'))
    slime_sheet().save(os.path.join(ASSETS, 'slime.png'))
    for name in ('wood.png', 'woodV.png', 'stone.png', 'slime.png'):
        print('wrote assets/' + name)


if __name__ == '__main__':
    main()
