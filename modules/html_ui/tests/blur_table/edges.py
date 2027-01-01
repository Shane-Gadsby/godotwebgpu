#!/usr/bin/env python3
"""Blur radii as the renderers draw them, against Chrome (task 619).

    python3 edges.py [results-folder ...]      (default: every tests/pixel/results/{chrome,godot,godot-*,web-*} folder that has the pictures)

Reads blur_edges.png (a black bar per radius on white: the bar's left edge) and backdrop_blur_edges.png (a backdrop-filter panel per radius
over a black and white page: the page's edge) of each results folder and prints, for every radius, the variance of the edge's slope along the
row through the middle of its element: for a Gaussian blur that is the radius squared, which is what Chrome draws. The last columns are the
variance as a share of the radius squared. Rows: 1.5, 3, 5, 8, 12 and 20 px.
"""

import os
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
RESULTS = os.path.join(HERE, "..", "pixel", "results")
RADII = [1.5, 3, 5, 8, 12, 20]


def luma(path):
    img = Image.open(path).convert("RGBA")
    bg = Image.new("RGBA", img.size, (255, 255, 255, 255))
    return np.asarray(Image.alpha_composite(bg, img).convert("L"), dtype=float)


def measure(folder):
    out = {}
    for name, bar in (("blur_edges", True), ("backdrop_blur_edges", False)):
        path = os.path.join(folder, name + ".png")
        if not os.path.exists(path):
            return None
        img = luma(path)
        vals = []
        for i in range(len(RADII)):
            y = 10 + i * 46 + 15
            if bar:
                # the bar's left edge, from white (left) to black (right): the slope is the drop; look between x = 10 and 110
                row = img[y]
                seg = row[10:110]
                d = -np.diff(
                    seg
                )  # signed, not clipped to the drops: a level of noise in the flat far from the edge then cancels
                x0 = 10
            else:
                row = img[y]
                seg = row[100:300]
                d = np.diff(seg)  # black left, white right: a rise
                x0 = 100
            total = d.sum()
            if total <= 0:
                vals.append(float("nan"))
                continue
            xs = np.arange(len(d)) + x0 + 0.5
            mean = (d * xs).sum() / total
            vals.append(float((d * (xs - mean) ** 2).sum() / total))
        out[name] = vals
    return out


def check(folders, mutate, max_radius=1e9, min_share=None):
    """Every radius of every folder within 70% to 125% of the radius squared (mutate: within 99% to 101%, which no renderer is: it must fail)."""
    low, high = (0.99, 1.01) if mutate else (min_share or 0.70, 1.25)
    bad = 0
    for f in folders:
        m = measure(f)
        if not m:
            print("{}: no pictures of blur_edges and backdrop_blur_edges".format(os.path.basename(f.rstrip("/"))))
            return 1
        for kind, vals in m.items():
            shares = [v / (r * r) for v, r in zip(vals, RADII)]
            off = [(r, s) for r, s in zip(RADII, shares) if r <= max_radius and not (low <= s <= high)]
            print(
                "{}: {} {}".format(
                    kind,
                    " ".join("%.0f%%" % (100 * s) for s in shares),
                    ("OFF at " + ", ".join(f"{r:g}px {100 * s:.0f}%" for r, s in off)) if off else "ok",
                )
            )
            bad += bool(off)
    return 1 if bad else 0


def main(argv):
    if "--check" in argv:
        argv = [a for a in argv if a != "--check"]
        mutate = "--mutate" in argv
        argv = [a for a in argv if a != "--mutate"]
        max_radius = 1e9
        if "--max-radius" in argv:
            at = argv.index("--max-radius")
            max_radius = float(argv[at + 1])
            argv = argv[:at] + argv[at + 2 :]
        min_share = None
        if "--min-share" in argv:
            at = argv.index("--min-share")
            min_share = float(argv[at + 1])
            argv = argv[:at] + argv[at + 2 :]
        sys.exit(check(argv, mutate, max_radius, min_share))
    folders = argv or [
        os.path.join(RESULTS, d)
        for d in sorted(os.listdir(RESULTS))
        if os.path.isdir(os.path.join(RESULTS, d)) and not d.endswith("diff")
    ]
    for kind in ("blur_edges", "backdrop_blur_edges"):
        print(f"{kind}: variance of the edge as a share of radius^2 (100% is a true Gaussian of that radius)")
        print(f"{'radius px':<28}" + "".join(f"{r:>9}" for r in RADII))
        for f in folders:
            m = measure(f)
            if not m:
                continue
            name = os.path.basename(f.rstrip("/"))
            print(f"{name:<28}" + "".join(f"{100 * v / (r * r):>8.0f}%" for v, r in zip(m[kind], RADII)))
        print()


if __name__ == "__main__":
    main(sys.argv[1:])
