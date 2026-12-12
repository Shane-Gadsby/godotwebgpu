"""Shaders in CSS, pictures: results/<method>/<fixture>.png against golden/<fixture>.png.

    python3 check.py [--results DIR] [--diff DIR] [--compat] [fixture ...]

A pixel is off when a channel differs by more than CHANNEL; a fixture passes when at most OFF of its pixels are off and its mean absolute
difference is at most MEAN (of 255). The goldens are made on this tree's Vulkan Forward+ render on the card, so a tolerance only has to
absorb driver rounding. A picture that is one flat colour fails whatever the golden says (a frame that never arrived). A difference image
(off pixels in red over a faint copy of the golden) goes to --diff for every fixture. Exit status 1 when a fixture fails or has no picture."""

import os
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
CHANNEL = 12
OFF = 0.002
MEAN = 0.5
# Compatibility (OpenGL) filters and samples a little differently: the same pictures within a looser bound, which still fails a missing effect.
COMPAT = (40, 0.02, 1.0)


def load(path):
    img = Image.open(path).convert("RGBA")
    bg = Image.new("RGBA", img.size, (255, 255, 255, 255))
    return np.asarray(Image.alpha_composite(bg, img).convert("RGB"), dtype=np.int16)


def main(argv):
    results = os.path.join(HERE, "results", "forward_plus")
    channel, off_max, mean_max = CHANNEL, OFF, MEAN
    diff_dir = None
    names = []
    i = 0
    while i < len(argv):
        if argv[i] == "--results":
            i += 1
            results = argv[i]
        elif argv[i] == "--compat":
            channel, off_max, mean_max = COMPAT
        elif argv[i] == "--diff":
            i += 1
            diff_dir = argv[i]
        else:
            names.append(argv[i].removesuffix(".html"))
        i += 1
    golden_dir = os.path.join(HERE, "golden")
    diff_dir = diff_dir or os.path.join(results, "diff")
    os.makedirs(diff_dir, exist_ok=True)
    if not names:
        names = sorted(f[:-4] for f in os.listdir(golden_dir) if f.endswith(".png"))
    failed = 0
    for n in names:
        gp = os.path.join(golden_dir, n + ".png")
        rp = os.path.join(results, n + ".png")
        if not os.path.exists(rp):
            print(f"FAIL {n:<28} no picture in {results}")
            failed += 1
            continue
        if not os.path.exists(gp):
            print(f"FAIL {n:<28} no golden (run.sh --update, after looking at the picture)")
            failed += 1
            continue
        a, b = load(gp), load(rp)
        if a.shape != b.shape:
            print(f"FAIL {n:<28} size {b.shape[:2]} against golden {a.shape[:2]}")
            failed += 1
            continue
        if (b.reshape(-1, 3) == b.reshape(-1, 3)[0]).all():
            print(f"FAIL {n:<28} the picture is one flat colour")
            failed += 1
            continue
        d = np.abs(a - b)
        off = d.max(axis=2) > channel
        share = off.mean()
        mean = d.mean()
        faint = (a * 0.25 + 191).astype(np.uint8)
        faint[off] = (255, 0, 0)
        Image.fromarray(faint).save(os.path.join(diff_dir, n + ".png"))
        ok = share <= off_max and mean <= mean_max
        failed += 0 if ok else 1
        print(
            "{} {:<28} off {:.4f}% mean {:.3f} max {}".format("ok  " if ok else "FAIL", n, share * 100, mean, d.max())
        )
    print(f"{len(names)} fixtures, {failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
