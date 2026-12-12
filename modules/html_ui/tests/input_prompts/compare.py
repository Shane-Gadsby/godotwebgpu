"""Input prompt pictures: results/<fixture>.png against golden/<fixture>.png.

    python3 compare.py [--results DIR] [--golden DIR] [--diff DIR] [fixture ...]

There is no browser to compare with (<godot-input> is ours), so the references are Godot's own pictures, looked at by eye when they
were made and kept in golden/. A pixel is off when a channel differs by more than CHANNEL; a fixture passes when the share of off pixels
is at most OFF and the mean absolute difference at most MEAN. Text caps (rows_text) are drawn by the font rasteriser, so a little
looser. Exit status 1 when a fixture fails or has no picture."""

import os
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
CHANNEL = 12
OFF = 0.0005
MEAN = 0.05
LOOSE = {"rows_text": (24, 0.004, 0.4)}


def load(path):
    return np.asarray(Image.open(path).convert("RGB"), dtype=np.int16)


def main(argv):
    results = os.path.join(HERE, "results")
    golden = os.path.join(HERE, "golden")
    diff = os.path.join(HERE, "results", "diff")
    names = []
    i = 0
    while i < len(argv):
        if argv[i] == "--results":
            i += 1
            results = argv[i]
        elif argv[i] == "--golden":
            i += 1
            golden = argv[i]
        elif argv[i] == "--diff":
            i += 1
            diff = argv[i]
        else:
            names.append(argv[i].removesuffix(".html"))
        i += 1
    if not names:
        names = sorted(f[:-4] for f in os.listdir(golden) if f.endswith(".png"))
    os.makedirs(diff, exist_ok=True)
    failed = 0
    for n in names:
        a_path = os.path.join(results, n + ".png")
        b_path = os.path.join(golden, n + ".png")
        if not os.path.exists(a_path) or not os.path.exists(b_path):
            print(f"FAIL {n}: no picture ({'results' if not os.path.exists(a_path) else 'golden'})")
            failed += 1
            continue
        a = load(a_path)
        b = load(b_path)
        if a.shape != b.shape:
            print(f"FAIL {n}: size {a.shape} against {b.shape}")
            failed += 1
            continue
        channel, off_max, mean_max = LOOSE.get(n, (CHANNEL, OFF, MEAN))
        d = np.abs(a - b).max(axis=2)
        off = float((d > channel).mean())
        mean = float(np.abs(a - b).mean())
        ok = off <= off_max and mean <= mean_max
        shot = (b * 0.25).astype(np.uint8)
        shot[d > channel] = (255, 0, 0)
        Image.fromarray(shot).save(os.path.join(diff, n + ".png"))
        print(
            f"{'ok  ' if ok else 'FAIL'} {n}: off {off * 100:.4f}% (max {off_max * 100:.4f}%), mean {mean:.4f} (max {mean_max}), worst {int(d.max())}"
        )
        failed += 0 if ok else 1
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
