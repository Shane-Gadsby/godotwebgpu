#!/usr/bin/env python3
"""Native Vulkan against the web export, per shot: a captioned side-by-side (native left, web right) and the pixel numbers.

    compare.py <native dir> <web dir> <out dir> [--noclouds <web dir of the control project>] [--floor <native dir, a second run>]
               [--max-mean M] [--min-clouds-delta D]

Numbers per shot, over RGB 0..255: mean absolute difference, 99th percentile, the share of pixels that differ by more
than 8, PSNR. With --noclouds, the web frame of the control project (the atmosphere, no clouds) is compared with the
native frame the same way: how much the clouds themselves move the picture, the yardstick the native-to-web numbers are
read against (a web frame whose clouds were missing would differ from native by about that much). With --floor, a second
native run of the same shot: the frame-to-frame noise of the clouds' temporal history alone.

Exit status 1 when a shot's mean difference to native is over --max-mean, or the clouds move a shot by less than
--min-clouds-delta (a control that cannot see the clouds would pass anything).
"""

import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont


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
    noclouds = floor = None
    max_mean = None
    min_delta = None
    pos = []
    while args:
        a = args.pop(0)
        if a == "--noclouds":
            noclouds = Path(args.pop(0))
        elif a == "--floor":
            floor = Path(args.pop(0))
        elif a == "--max-mean":
            max_mean = float(args.pop(0))
        elif a == "--min-clouds-delta":
            min_delta = float(args.pop(0))
        else:
            pos.append(a)
    native, web, out = Path(pos[0]), Path(pos[1]), Path(pos[2])
    out.mkdir(parents=True, exist_ok=True)
    print(
        f"{'shot':14} {'mean':>7} {'p99':>6} {'>8 (%)':>7} {'PSNR':>6} | {'no clouds vs native (mean)':>27} | {'native vs native (mean)':>24}"
    )
    bad = []
    for f in sorted(native.glob("*.png")):
        if not (web / f.name).exists() or f.name.startswith("video_"):
            continue
        n, w = load(f), load(web / f.name)
        m, p99, over, psnr = stats(n, w)
        extra_a = extra_b = ""
        if noclouds is not None and (noclouds / f.name).exists():
            d = stats(n, load(noclouds / f.name))[0]
            extra_a = f"{d:.3f}"
            if min_delta is not None and d < min_delta:
                bad.append(f"{f.stem}: the clouds move the picture by only {d:.3f}")
        if floor is not None and (floor / f.name).exists():
            extra_b = f"{stats(n, load(floor / f.name))[0]:.3f}"
        print(f"{f.stem:14} {m:7.3f} {p99:6.1f} {over:7.2f} {psnr:6.1f} | {extra_a:>27} | {extra_b:>24}")
        if max_mean is not None and m > max_mean:
            bad.append(f"{f.stem}: mean difference {m:.3f} over {max_mean}")
        left, right = Image.fromarray(n.astype(np.uint8)), Image.fromarray(w.astype(np.uint8))
        caption(left, "native Vulkan")
        caption(right, "web (WebGPU)")
        sheet = Image.new("RGB", (left.width + right.width + 4, left.height), (255, 255, 255))
        sheet.paste(left, (0, 0))
        sheet.paste(right, (left.width + 4, 0))
        sheet.save(out / f"{f.stem}_native_left_web_right.png")
    for b in bad:
        print("FAIL:", b)
    sys.exit(1 if bad else 0)


main()
