#!/usr/bin/env python3
"""The profile of a blur, against a Gaussian of the radius (task 749).

    python3 profile.py [--check [--mutate]] <folder of edge_<r>.png and dot_<r>.png> ...

CSS blur(r) is a Gaussian of standard deviation r, and Chrome 159 with the GPU draws exactly that (measured: a bar's edge has a
standard deviation of 99.4% to 100.1% of r, 10-90% width of 2.563 r, at 2 to 32 px). Reads the pictures profile.gd made (a black bar's left
edge, a black 24 px square) and prints, for every radius, the standard deviation of the edge's slope, the width in which it rises from 10% to
90% (a Gaussian: 2.563 sigma), and the deviation of the square's profile along its row and its column once the square's own variance
(24^2 / 12) is taken out. With --check each is judged within 5% (edge deviation), 7% (dot deviation) and 6% (width) of the radius's value, and
--mutate asks for 1% (no renderer is that close: it must fail).
"""

import math
import os
import sys

import numpy as np
from PIL import Image

RADII = [2, 4, 8, 16, 32]
DOT = 24.0


def ink(path):
    img = Image.open(path).convert("RGBA")
    bg = Image.new("RGBA", img.size, (255, 255, 255, 255))
    return 255.0 - np.asarray(Image.alpha_composite(bg, img).convert("L"), dtype=float)


def edge(img):
    f = img[150, 20:260] / 255.0  # from white to black across x = 150
    lsf = np.clip(np.diff(f), 0, None)
    total = lsf.sum()
    xs = np.arange(len(lsf)) + 20.5
    mean = (lsf * xs).sum() / total
    sigma = math.sqrt((lsf * (xs - mean) ** 2).sum() / total)
    cdf = np.cumsum(lsf) / total
    width = float(np.interp(0.9, cdf, xs) - np.interp(0.1, cdf, xs))
    return sigma, width


def dot(img):
    out = []
    for prof in (img[150, 100:300], img[50:250, 200]):
        f = prof / 255.0
        xs = np.arange(len(f)) + 0.5
        mean = (f * xs).sum() / f.sum()
        var = (f * (xs - mean) ** 2).sum() / f.sum() - DOT * DOT / 12.0
        out.append(math.sqrt(max(var, 0.0)))
    return out


def measure(folder):
    out = {}
    for r in RADII:
        e = os.path.join(folder, "edge_%d.png" % r)
        d = os.path.join(folder, "dot_%d.png" % r)
        if not (os.path.exists(e) and os.path.exists(d)):
            return None
        sigma, width = edge(ink(e))
        out[r] = (sigma, width, *dot(ink(d)))
    return out


def main(argv):
    check = "--check" in argv
    mutate = "--mutate" in argv
    folders = [a for a in argv if not a.startswith("--")]
    tol_sigma, tol_width, tol_dot = (
        (0.01, 0.01, 0.01) if mutate else (0.05, 0.06, 0.07)
    )  # (a square's tails at 32 px are 2 levels of 255: Chrome's own reads 96%)
    bad = 0
    for f in folders:
        m = measure(f)
        name = os.path.basename(f.rstrip("/"))
        if m is None:
            print(f"{name}: no pictures")
            bad += 1
            continue
        print(
            f"{name}:  radius     edge sigma   edge 10-90 width    dot sigma (row, column)    [true: sigma = r, width = 2.563 r]"
        )
        for r, (s, w, da, db) in m.items():
            off = []
            if abs(s / r - 1) > tol_sigma:
                off.append("edge sigma")
            if abs(w / (2.563 * r) - 1) > tol_width:
                off.append("width")
            if abs(da / r - 1) > tol_dot or abs(db / r - 1) > tol_dot:
                off.append("dot")
            print(
                "   %3d px   %5.2f (%3.0f%%)   %6.2f (%3.0f%%)   %5.2f %5.2f (%3.0f%% %3.0f%%)  %s"
                % (
                    r,
                    s,
                    100 * s / r,
                    w,
                    100 * w / (2.563 * r),
                    da,
                    db,
                    100 * da / r,
                    100 * db / r,
                    ("OFF: " + ", ".join(off)) if off else "ok",
                )
            )
            bad += bool(off)
    return 1 if (check and bad) else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
