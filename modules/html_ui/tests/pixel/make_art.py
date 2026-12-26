"""Generates the art the pixel fixtures use: art/frame48.png (a 48x48 game-UI frame with a 16 px slice: distinct corners,
striped edges so repeat, round and space show, a dotted centre) and art/icon8.png (an 8x8 pixel-art heart; icon7.png is a 7x7 crop of it) and sprite sheet
art/sheet32.png of four 8x8 frames). Deterministic; the PNGs are committed, this only documents where they came from.
Run: python3 make_art.py"""

import os

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ART = os.path.join(HERE, "art")
os.makedirs(ART, exist_ok=True)


def frame():
    img = Image.new("RGBA", (48, 48), (0, 0, 0, 0))
    px = img.load()
    gold, dark, light = (218, 165, 32, 255), (60, 40, 20, 255), (255, 236, 160, 255)
    for y in range(48):
        for x in range(48):
            cx, cy = x // 16, y // 16
            lx, ly = x % 16, y % 16
            col = (30, 34, 48, 255)  # the centre: dark slate with a dot grid
            if (lx % 4 == 2) and (ly % 4 == 2):
                col = (70, 80, 110, 255)
            on_border = cx != 1 or cy != 1
            if on_border:
                if cx == 1:  # top and bottom edges: vertical stripes every 4 px
                    col = gold if (lx // 2) % 2 == 0 else dark
                    col = col if (ly >= 4 and ly < 12) else dark
                    if ly in (0, 15):
                        col = light
                elif cy == 1:  # left and right edges: horizontal stripes
                    col = gold if (ly // 2) % 2 == 0 else dark
                    col = col if (lx >= 4 and lx < 12) else dark
                    if lx in (0, 15):
                        col = light
                else:  # corners: a diamond of a different colour in each
                    palette = {
                        (0, 0): (200, 60, 60),
                        (2, 0): (60, 160, 70),
                        (0, 2): (60, 90, 200),
                        (2, 2): (170, 80, 190),
                    }
                    base = palette[(cx, cy)] + (255,)
                    d = abs(lx - 7.5) + abs(ly - 7.5)
                    col = light if d < 3 else (base if d < 9 else dark)
            px[x, y] = col
    img.save(os.path.join(ART, "frame48.png"))


def icon():
    heart = [
        "..xx.xx.",
        ".xrrxrrx",
        ".xrrrrrx",
        ".xrrrrrx",
        "..xrrrx.",
        "...xrx..",
        "....x...",
        "........",
    ]
    img = Image.new("RGBA", (8, 8), (0, 0, 0, 0))
    for y, row in enumerate(heart):
        for x, c in enumerate(row):
            if c == "x":
                img.putpixel((x, y), (90, 10, 30, 255))
            elif c == "r":
                img.putpixel((x, y), (255, 70, 90, 255))
    img.save(os.path.join(ART, "icon8.png"))
    # art/icon7.png: the same heart without its empty bottom row and left column, for image_rendering_nearest. 7 shares no factor with the
    # sizes that fixture scales it to, so no pixel centre lands exactly between two texels: GPUs may round such a tie either way (task 942).
    img.crop((1, 0, 8, 7)).save(os.path.join(ART, "icon7.png"))
    sheet = Image.new("RGBA", (32, 8), (0, 0, 0, 0))
    for f in range(4):
        for y in range(8):
            for x in range(8):
                on = (x + y + f) % 4 == 0 or (x == f * 2 and y < 4)
                sheet.putpixel((f * 8 + x, y), (40 + 50 * f, 200 - 40 * f, 120, 255) if on else (20, 24, 36, 255))
    sheet.save(os.path.join(ART, "sheet32.png"))


def mask_star():
    """art/mask_star.png: a 64x64 soft-edged five-point star in white on transparent (an alpha mask with a smooth falloff)."""
    import math

    size = 64
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    px = img.load()
    pts = []
    for i in range(10):
        r = 30 if i % 2 == 0 else 13
        a = -math.pi / 2 + i * math.pi / 5
        pts.append((32 + r * math.cos(a), 32 + r * math.sin(a)))

    def inside(x, y):
        c = False
        j = len(pts) - 1
        for i in range(len(pts)):
            xi, yi = pts[i]
            xj, yj = pts[j]
            if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi) + xi:
                c = not c
            j = i
        return c

    for y in range(size):
        for x in range(size):
            n = sum(inside(x + 0.125 + 0.25 * i, y + 0.125 + 0.25 * k) for i in range(4) for k in range(4))
            if n:
                px[x, y] = (255, 255, 255, int(round(255 * n / 16)))
    img.save(os.path.join(ART, "mask_star.png"))


def mask_ramp():
    """art/mask_ramp.png: a 64x32 opaque ramp from black on the left to white on the right, with a red and a blue block: what a
    luminance mask reads (an alpha mask sees it all as solid)."""
    img = Image.new("RGBA", (64, 32), (0, 0, 0, 255))
    px = img.load()
    for y in range(32):
        for x in range(64):
            v = int(round(255 * x / 63))
            px[x, y] = (v, v, v, 255)
            if 8 <= x < 24 and 8 <= y < 24:
                px[x, y] = (255, 0, 0, 255)
            if 40 <= x < 56 and 8 <= y < 24:
                px[x, y] = (0, 0, 255, 255)
    img.save(os.path.join(ART, "mask_ramp.png"))


def food():
    """art/food32.png: a 32x32 coloured picture with soft edges, a translucent glaze and a hole: a game icon that gets an outline
    (task 548: a filtered <img> drawn as shifted silhouettes). Made at 8x and averaged down, so its edge pixels have every alpha."""
    n = 8
    big = Image.new("RGBA", (32 * n, 32 * n), (0, 0, 0, 0))
    px = big.load()
    for y in range(32 * n):
        for x in range(32 * n):
            fx, fy = (x + 0.5) / n, (y + 0.5) / n
            d = ((fx - 15.6) ** 2 + (fy - 17.2) ** 2) ** 0.5
            if d < 11.3 and not (((fx - 15.6) ** 2 + (fy - 17.2) ** 2) ** 0.5 < 3.1):  # a ring with a hole
                px[x, y] = (
                    (214, 60, 52, 255) if fy > 14 else (240, 170, 40, 160)
                )  # red below, a translucent glaze above
            if 13.5 < fx < 17.9 and 3.0 < fy < 8.6 + (fx - 13.5) * 0.5:  # a stalk
                px[x, y] = (60, 150, 70, 255)
    img = Image.new("RGBA", (32, 32))
    out = img.load()
    for y in range(32):
        for x in range(32):
            acc = [0, 0, 0, 0]
            for j in range(n):
                for i in range(n):
                    r, g, b, a = px[x * n + i, y * n + j]
                    acc[0] += r * a
                    acc[1] += g * a
                    acc[2] += b * a
                    acc[3] += a
            if acc[3] == 0:
                out[x, y] = (0, 0, 0, 0)
            else:
                out[x, y] = (
                    round(acc[0] / acc[3]),
                    round(acc[1] / acc[3]),
                    round(acc[2] / acc[3]),
                    round(acc[3] / (n * n)),
                )
    img.save(os.path.join(ART, "food32.png"))


frame()
icon()
mask_star()
mask_ramp()
food()
