"""Makes the installer's wizard pictures in the ParasiteGames look (installer/art/*.bmp).

Built from the launcher's own art (launcher/Assets: the emblem, smoke and veins; all rights reserved, see
ASSETS-LICENSE.md) and the Oswald font in docs/assets/fonts. Inno Setup wants a tall picture for the welcome and
finish pages and a small one for the other pages, each at 100/125/150/200 % for high-DPI screens.

    python tools/release/make_installer_art.py
"""
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parents[2]
ASSETS = ROOT / "launcher" / "Assets"
FONT = ROOT / "docs" / "assets" / "fonts" / "Oswald-Bold.ttf"
OUT = ROOT / "installer" / "art"

INK = (13, 10, 11)
RED = (220, 42, 34)
GOLD = (212, 165, 44)
TEXT = (243, 237, 231)

TALL = {100: (164, 314), 125: (205, 393), 150: (246, 471), 200: (328, 628)}
SMALL = {100: 55, 125: 69, 150: 83, 200: 110}


def layer(name: str) -> Image.Image:
    return Image.open(ASSETS / name).convert("RGBA")


def glow_emblem(size: int) -> Image.Image:
    """The emblem with a soft red glow behind it, on a transparent square twice its size."""
    emblem = layer("emblem.png").resize((size, size), Image.LANCZOS)
    # The emblem sits on a near-black square: make dark pixels see-through so only the mark shows.
    lum = emblem.convert("L").point(lambda v: 0 if v < 28 else min(255, int((v - 28) * 2.2)))
    emblem.putalpha(ImageChops.multiply(emblem.getchannel("A"), lum))
    canvas = Image.new("RGBA", (size * 2, size * 2), (0, 0, 0, 0))
    halo = Image.new("RGBA", canvas.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(halo)
    r = int(size * 0.62)
    c = size
    d.ellipse((c - r, c - r, c + r, c + r), fill=RED + (150,))
    halo = halo.filter(ImageFilter.GaussianBlur(size * 0.28))
    canvas.alpha_composite(halo)
    canvas.alpha_composite(emblem, (size // 2, size // 2))
    return canvas


def tall(w: int, h: int, scale: float) -> Image.Image:
    img = Image.new("RGBA", (w, h), INK + (255,))
    # smoke rising from the bottom, veins creeping in from the left
    for name, alpha in (("smoke_back.png", 0.38), ("smoke_front.png", 0.26)):
        s = layer(name)
        sh = int(h * 0.75)
        sw = int(s.width * sh / s.height)
        s = s.resize((sw, sh), Image.LANCZOS)
        s.putalpha(s.getchannel("A").point(lambda a, k=alpha: int(a * k)))
        img.alpha_composite(s, ((w - sw) // 2, h - sh))
    v = layer("veins_left.png")
    vs = int(h * 0.9)
    v = v.resize((vs, vs), Image.LANCZOS)
    v.putalpha(v.getchannel("A").point(lambda a: int(a * 0.6)))
    img.alpha_composite(v, (-int(vs * 0.55), int(h * 0.05)))
    # darken towards the top so the emblem and the words stand out
    shade = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    sd = ImageDraw.Draw(shade)
    for y in range(h):
        top = max(0.0, 1 - y / (h * 0.62))          # dark behind the emblem and name
        bottom = max(0.0, (y - h * 0.82) / (h * 0.18))  # and a little at the very bottom
        sd.line([(0, y), (w, y)], fill=INK + (int(170 * top + 120 * bottom),))
    img.alpha_composite(shade)

    e = glow_emblem(int(64 * scale))
    img.alpha_composite(e, ((w - e.width) // 2, int(h * 0.10)))
    d = ImageDraw.Draw(img)
    big = ImageFont.truetype(str(FONT), int(30 * scale))
    y = int(h * 0.10) + e.height - int(12 * scale)
    for word, colour in (("PARASITE", RED), ("CLIENT", TEXT)):
        tw = d.textlength(word, font=big)
        d.text(((w - tw) / 2, y), word, font=big, fill=colour)
        y += int(34 * scale)
    # the red-to-gold line under the name
    lw, ly = int(w * 0.46), y + int(10 * scale)
    for i in range(lw):
        t = i / max(1, lw - 1)
        col = tuple(int(RED[k] + (GOLD[k] - RED[k]) * t) for k in range(3))
        d.line([((w - lw) // 2 + i, ly), ((w - lw) // 2 + i, ly + max(1, int(2 * scale)))], fill=col)
    return img.convert("RGB")


def small(size: int) -> Image.Image:
    img = Image.new("RGBA", (size, size), INK + (255,))
    e = glow_emblem(int(size * 0.62))
    img.alpha_composite(e, ((size - e.width) // 2, (size - e.height) // 2))
    return img.convert("RGB")


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    for pct, (w, h) in TALL.items():
        tall(w, h, w / 164).save(OUT / f"wizard_{pct}.bmp")
    for pct, s in SMALL.items():
        small(s).save(OUT / f"wizard_small_{pct}.bmp")
    print(f"wrote {len(TALL) + len(SMALL)} pictures to {OUT.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
