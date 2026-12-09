#!/usr/bin/env python3
"""Native Vulkan against the web export, per shot: a captioned side-by-side (native left, web right) and the pixel numbers.

    compare.py <native dir> <web dir> <out dir> [--control <native dir made with --aerial=0>] [--prefix geo_]

Numbers per shot, over RGB 0..255: mean absolute difference, 99th percentile, the share of pixels that differ by more
than 8, PSNR, and the same over the band that holds the distant scenery (rows 200..400 of 720). With --control, the
native frame without the aerial perspective is compared the same way: how much the haze itself moves the picture, which
is the yardstick the native-to-web numbers are read against (a web frame that had lost its haze would differ by about
that much).
"""

import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

BAND = (200, 400)


def load(path):
    return np.asarray(Image.open(path).convert("RGB"), dtype=np.int16)


def stats(a, b):
    d = np.abs(a - b)
    mse = float(np.mean((a - b).astype(np.float64) ** 2))
    psnr = 99.0 if mse == 0 else 10 * np.log10(255.0**2 / mse)
    return float(d.mean()), float(np.percentile(d, 99)), 100.0 * float((d.max(axis=2) > 8).mean()), psnr


def caption(img, text):
    draw = ImageDraw.Draw(img)
    try:
        font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 22)
    except OSError:
        font = ImageFont.load_default()
    box = draw.textbbox((8, 6), text, font=font)
    draw.rectangle((box[0] - 6, box[1] - 4, box[2] + 6, box[3] + 4), fill=(0, 0, 0))
    draw.text((8, 6), text, fill=(255, 255, 255), font=font)


def main():
    args = sys.argv[1:]
    control = None
    prefix = ""
    pos = []
    while args:
        a = args.pop(0)
        if a == "--control":
            control = Path(args.pop(0))
        elif a == "--prefix":
            prefix = args.pop(0)
        else:
            pos.append(a)
    native, web, out = Path(pos[0]), Path(pos[1]), Path(pos[2])
    out.mkdir(parents=True, exist_ok=True)
    print(
        f"{'shot':18} {'mean':>8} {'p99':>6} {'>8 (%)':>7} {'PSNR':>7} | {'band':>8} {'p99':>7} | no haze vs native (mean, band)"
    )
    for f in sorted(native.glob(prefix + "*.png")):
        if not (web / f.name).exists() or f.name.startswith("sweep_"):
            continue
        n, w = load(f), load(web / f.name)
        m, p99, over, psnr = stats(n, w)
        bm, bp99, _, _ = stats(n[BAND[0] : BAND[1]], w[BAND[0] : BAND[1]])
        extra = ""
        if control is not None and (control / f.name).exists():
            c = load(control / f.name)
            extra = f"{stats(n, c)[0]:.2f}, {stats(n[BAND[0] : BAND[1]], c[BAND[0] : BAND[1]])[0]:.2f}"
        print(f"{f.stem:18} {m:8.3f} {p99:6.1f} {over:7.2f} {psnr:7.1f} | {bm:8.3f} {bp99:7.1f} | {extra}")
        left, right = Image.fromarray(n.astype(np.uint8)), Image.fromarray(w.astype(np.uint8))
        caption(left, "native Vulkan")
        caption(right, "web (WebGPU)")
        sheet = Image.new("RGB", (left.width + right.width + 4, left.height), (255, 255, 255))
        sheet.paste(left, (0, 0))
        sheet.paste(right, (left.width + 4, 0))
        sheet.save(out / (f"{f.stem}_native_left_web_right.png"))


main()
