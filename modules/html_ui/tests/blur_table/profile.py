#!/usr/bin/env python3
"""The profile of a blur, against a Gaussian of the radius (task 749).

    python3 profile.py [--check [--mutate]] <folder of edge_<r>.png, dot_<r>.png and shape_<r>.png> ...

CSS blur(r) is a Gaussian of standard deviation r, and Chrome 159 with the GPU draws exactly that (measured: a bar's edge has a
standard deviation of 99.4% to 100.1% of r, 10-90% width of 2.563 r, at 2 to 32 px). Reads the pictures profile.gd made (a black bar's left
edge, a black 24 px square) and prints, for every radius, the standard deviation of the edge's slope, the width in which it rises from 10% to
90% (a Gaussian: 2.563 sigma), and the deviation of the square's profile along its row and its column once the square's own variance
(24^2 / 12) is taken out. With --check each is judged within 5% (edge deviation), 7% (dot deviation) and 6% (width) of the radius's value, the shape pages within SHAPE_LIMITS, and
--mutate asks for 1% and a tenth of the limits (no renderer is that close: it must fail).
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


# The shape pages (shape_<r>.html: two 32 px dots and a 45 degree edge, the whole picture blurred by r; shape_0 is sharp). The truth is
# the sharp picture blurred here by a Gaussian of r, so only the shape of the blur is judged, not where the edges are.
SHAPE_RADII = [4, 8, 16, 32]
SHAPE_DOTS = [(70, 70), (93, 219)]  # centres in the page
# The ripple is the measure of a patterned blur (task 749, part four: Mobile and Compatibility were 1.2 to 1.5 levels and are 0.3 to 0.4;
# Forward+ is 0.2 to 0.5, Chrome on the GPU up to 0.3). The looser rest at 32 px is Forward+'s. The limits, per radius: dot rms (% of the peak), dot anisotropy (%), edge rms (levels of 255), ripple along the edge (levels).
SHAPE_LIMITS = {4: (1.0, 3.0, 1.2, 0.6), 8: (1.2, 4.0, 1.2, 0.6), 16: (2.0, 5.0, 1.2, 0.6), 32: (4.0, 12.0, 1.9, 0.6)}


def gaussian(a, s):
    r = int(4 * s) + 1
    x = np.arange(-r, r + 1)
    k = np.exp(-x * x / (2.0 * s * s))
    k /= k.sum()
    p = np.pad(a, r, mode="edge")
    for axis in (0, 1):
        n = p.shape[axis] + len(k) - 1
        kf = np.fft.rfft(k, n).reshape((-1, 1) if axis == 0 else (1, -1))
        q = np.fft.irfft(np.fft.rfft(p, n, axis=axis) * kf, n, axis=axis)
        p = q.take(range(r, r + p.shape[axis]), axis=axis)
    return p[r:-r, r:-r]


def half_radius(img, cx, cy, reach):
    """How far from (cx, cy) the ink falls to half of what it is there, along 16 directions."""
    out = []
    for a in np.arange(16) * math.pi / 8:
        t = np.arange(0, reach, 0.25)
        px = cx + t * math.cos(a) - 0.5
        py = cy + t * math.sin(a) - 0.5
        x0 = np.floor(px).astype(int)
        y0 = np.floor(py).astype(int)
        fx = px - x0
        fy = py - y0
        v = (
            img[y0, x0] * (1 - fx) * (1 - fy) + img[y0, x0 + 1] * fx * (1 - fy) + img[y0 + 1, x0] * (1 - fx) * fy
        ) + img[y0 + 1, x0 + 1] * fx * fy
        below = np.nonzero(v < 0.5 * v[0])[0]
        out.append(t[below[0]] if len(below) else reach)
    return np.array(out)


def shape(sharp, got, r):
    ideal = gaussian(sharp, r)
    rel, aniso = [], []
    for cx, cy in SHAPE_DOTS:
        h = min(3 * r, 60)
        ii = ideal[cy - h : cy + h, cx - h : cx + h]
        gg = got[cy - h : cy + h, cx - h : cx + h]
        peak = ii.max()
        rel.append(100 * np.sqrt(((gg - ii) ** 2)[ii > 0.05 * peak].mean()) / peak)
        rad = half_radius(got, cx, cy, min(3 * r + 16, 66))
        off = rad - half_radius(
            ideal, cx, cy, min(3 * r + 16, 66)
        )  # a blurred square is not round at a small r: judged against the truth's own
        aniso.append(100 * (off.max() - off.min()) / rad.mean())
    m = min(3 * r, 96) + 2
    yy, xx = np.mgrid[m : sharp.shape[0] - m, m : sharp.shape[1] - m]
    band = np.abs(ideal[yy, xx] - 127.5) < 120
    band &= (xx + yy > 370) & (xx + yy < 510)  # the edge (x + y = 440), not the dots
    e = (got - ideal)[yy, xx][band]
    key = (xx + yy)[band]
    val = got[yy, xx][band]
    mean = np.bincount(key, val) / np.maximum(np.bincount(key), 1)
    ripple = np.sqrt(((val - mean[key]) ** 2).mean())  # what varies along the edge, where a Gaussian is the same
    return float(np.mean(rel)), float(np.mean(aniso)), float(np.sqrt((e**2).mean())), float(ripple)


def shape_check(folder, name, mutate):
    sharp_path = os.path.join(folder, "shape_0.png")
    if not os.path.exists(sharp_path):
        print(f"{name}: no shape pictures")
        return 1
    sharp = ink(sharp_path)
    print(
        f"{name}:  shape   dot rms %   dot anisotropy %   edge rms   ripple along the edge   [against the sharp picture's true Gaussian]"
    )
    bad = 0
    for r in SHAPE_RADII:
        got = shape(sharp, ink(os.path.join(folder, "shape_%d.png" % r)), r)
        lim = [v * 0.1 for v in SHAPE_LIMITS[r]] if mutate else SHAPE_LIMITS[r]
        off = [n for n, v, top in zip(["dot", "anisotropy", "edge", "ripple"], got, lim) if v > top]
        print(
            "   %3d px   %6.2f      %6.2f            %5.2f      %5.2f   %s"
            % (r, *got, ("OFF: " + ", ".join(off)) if off else "ok")
        )
        bad += bool(off)
    return bad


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
        bad += shape_check(f, name, mutate)
    return 1 if (check and bad) else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
