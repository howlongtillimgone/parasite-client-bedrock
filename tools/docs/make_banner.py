"""Builds the README / docs banner and icons from the launcher's art (launcher/Assets, launcher/Fonts).

    python tools/docs/make_banner.py

Writes docs/assets/banner.png (1280x400), docs/assets/emblem.png and docs/assets/favicon.png, and copies the Oswald
fonts the docs theme uses into docs/assets/fonts. The art is (c) ParasiteGames, all rights reserved (ASSETS-LICENSE.md).
"""
import os
import shutil
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
ASSETS = os.path.join(ROOT, 'launcher', 'Assets')
FONTS = os.path.join(ROOT, 'launcher', 'Fonts')
OUT = os.path.join(ROOT, 'docs', 'assets')

RED, GOLD, INK, TEXT = (220, 42, 34), (212, 165, 44), (11, 8, 9), (243, 237, 231)


def layer(img, path, box, alpha):
    art = Image.open(path).convert('RGBA')
    art = art.resize((box[2] - box[0], box[3] - box[1]), Image.LANCZOS)
    if alpha < 1:
        a = art.getchannel('A').point(lambda v: int(v * alpha))
        art.putalpha(a)
    img.alpha_composite(art, (box[0], box[1]))


def banner(w=1280, h=400):
    img = Image.new('RGBA', (w, h), INK + (255,))
    layer(img, os.path.join(ASSETS, 'smoke_back.png'), (-120, -40, w + 120, h + 60), 0.75)
    layer(img, os.path.join(ASSETS, 'smoke_front.png'), (-60, 40, w + 200, h + 140), 0.55)
    vh = int(h * 1.5)
    layer(img, os.path.join(ASSETS, 'veins_left.png'), (-vh // 2, (h - vh) // 2, vh // 2, (h + vh) // 2), 0.85)
    layer(img, os.path.join(ASSETS, 'veins_right.png'), (w - vh // 2, (h - vh) // 2, w + vh // 2, (h + vh) // 2), 0.85)
    # Darken the middle a little so the wordmark reads.
    shade = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    ImageDraw.Draw(shade).ellipse((w * 0.15, h * 0.05, w * 0.85, h * 0.95), fill=(8, 5, 6, 150))
    img.alpha_composite(shade.filter(ImageFilter.GaussianBlur(60)))

    d = ImageDraw.Draw(img)
    big = ImageFont.truetype(os.path.join(FONTS, 'Oswald-Bold.ttf'), 104)
    tag = ImageFont.truetype(os.path.join(FONTS, 'SpecialElite-Regular.ttf'), 27)
    small = ImageFont.truetype(os.path.join(FONTS, 'Oswald-Regular.ttf'), 21)
    em = Image.open(os.path.join(ASSETS, 'emblem.png')).convert('RGBA').resize((150, 150), Image.LANCZOS)
    w1 = d.textlength('PARASITE ', font=big)
    w2 = d.textlength('CLIENT', font=big)
    total = 150 + 34 + w1 + w2
    x0 = int((w - total) / 2)
    y0 = 92
    # A red glow behind the emblem.
    glow = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    ImageDraw.Draw(glow).ellipse((x0 - 20, y0 - 10, x0 + 170, y0 + 180), fill=RED + (120,))
    img.alpha_composite(glow.filter(ImageFilter.GaussianBlur(30)))
    img.alpha_composite(em, (x0, y0))
    tx = x0 + 150 + 34
    for dx, dy, col in ((3, 4, (0, 0, 0, 170)), (0, 0, None)):
        d.text((tx + dx, y0 + 4 + dy), 'PARASITE ', font=big, fill=col or RED + (255,))
        d.text((tx + w1 + dx, y0 + 4 + dy), 'CLIENT', font=big, fill=col or TEXT + (255,))
    # Red -> gold line, tagline, small print.
    ly = y0 + 172
    for i in range(int(total)):
        t = i / total
        c = tuple(int(RED[k] + (GOLD[k] - RED[k]) * t) for k in range(3))
        d.line((x0 + i, ly, x0 + i, ly + 2), fill=c + (255,))
    line = 'Overpowered in your own worlds. Fair everywhere else.'
    d.text(((w - d.textlength(line, font=tag)) / 2, ly + 18), line, font=tag, fill=(230, 220, 212, 255))
    sub = 'A mod client for Minecraft: Bedrock Edition on Windows'
    d.text(((w - d.textlength(sub.upper(), font=small)) / 2, ly + 62), sub.upper(), font=small, fill=(180, 168, 160, 255))
    return img.convert('RGB')


def main():
    os.makedirs(os.path.join(OUT, 'fonts'), exist_ok=True)
    banner().save(os.path.join(OUT, 'banner.png'), optimize=True)
    em = Image.open(os.path.join(ASSETS, 'emblem.png')).convert('RGBA')
    em.save(os.path.join(OUT, 'emblem.png'))
    em.resize((64, 64), Image.LANCZOS).save(os.path.join(OUT, 'favicon.png'))
    for f in ('Oswald-Bold.ttf', 'Oswald-Regular.ttf', 'Oswald-OFL.txt'):
        shutil.copy(os.path.join(FONTS, f), os.path.join(OUT, 'fonts', f))
    print('wrote', os.path.join(OUT, 'banner.png'))


if __name__ == '__main__':
    main()
