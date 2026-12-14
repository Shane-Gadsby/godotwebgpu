#!/usr/bin/env python3
"""Pictures of one error threshold against another (TASKS.md 2.72, board task 146).

    threshold_compare.py pair a.png b.png          one line: rmse, worst 1/16 x 1/16 block, share of pixels off by over 8/255
    threshold_compare.py seq ref_dir dir           the same over every fNNNN.png both folders hold, and the frame to frame
                                                   change of the difference (a cut that pops shows as a jump there)
    threshold_compare.py profile log [skip]        the mean of the GPU PROFILE one-second samples of a --gpu-profile log,
                                                   leaving out the first `skip` (2), one "name=ms" per stamp

RMSE and the block are fractions of full scale, as compare.gd reports them, so the numbers read the same as run.sh's.
"""

import re
import sys
from pathlib import Path

import numpy as np
from PIL import Image


def load(path):
    return np.asarray(Image.open(path).convert("RGB"), dtype=np.float32)


def metrics(a, b):
    if a.shape != b.shape:
        raise SystemExit(f"size differs: {a.shape} {b.shape}")
    d = a - b
    rmse = float(np.sqrt(np.mean(d * d)) / 255.0)
    h, w, _ = a.shape
    bh, bw = max(h // 16, 1), max(w // 16, 1)
    dd = (d * d)[: bh * 16, : bw * 16].reshape(16, bh, 16, bw, 3)
    block = float(np.sqrt(dd.mean(axis=(1, 3, 4))).max() / 255.0)
    off = float(np.mean(np.abs(d).max(axis=2) > 8.0))
    return rmse, block, off, d


def main():
    mode = sys.argv[1]
    if mode == "pair":
        r, b, o, _ = metrics(load(sys.argv[2]), load(sys.argv[3]))
        print(f"VGTHR rmse={r:.5f} block={b:.5f} off={o:.5f}")
    elif mode == "seq":
        ref, other = Path(sys.argv[2]), Path(sys.argv[3])
        names = sorted(p.name for p in ref.glob("f*.png") if (other / p.name).exists())
        if not names:
            raise SystemExit("VGTHR no frames in common")
        rows, prev = [], None
        for n in names:
            r, b, o, d = metrics(load(ref / n), load(other / n))
            # How much the difference itself changed since the last frame: a level switching in one frame is a jump here,
            # a difference that only follows the camera is not.
            jump = 0.0 if prev is None else float(np.sqrt(np.mean((d - prev) ** 2)) / 255.0)
            prev = d
            rows.append((r, b, o, jump))
        a = np.array(rows)
        print(
            f"VGTHR frames={len(rows)} rmse_mean={a[:, 0].mean():.5f} rmse_max={a[:, 0].max():.5f} "
            f"block_max={a[:, 1].max():.5f} off_mean={a[:, 2].mean():.5f} jump_mean={a[1:, 3].mean():.5f} "
            f"jump_max={a[1:, 3].max():.5f}"
        )
    elif mode == "profile":
        skip = int(sys.argv[3]) if len(sys.argv) > 3 else 2
        samples, cur = [], None
        for line in Path(sys.argv[2]).read_text(errors="replace").splitlines():
            m = re.match(r"GPU PROFILE \(total ([0-9.eE+-]+)ms\)", line)
            if m:
                cur = {"total": float(m.group(1))}
                samples.append(cur)
                continue
            m = re.match(r"\s+-(.+): ([0-9.eE+-]+)ms$", line)
            if m and cur is not None:
                cur[m.group(1)] = float(m.group(2))
        samples = samples[skip:]
        if not samples:
            raise SystemExit("VGTHR no GPU PROFILE samples")
        keys = sorted({k for s in samples for k in s})
        print(f"samples={len(samples)}")
        for k in keys:
            # A stamp under 0.01 ms is left out of a sample by the printer, so it counts as 0 there.
            print(f"{k}={sum(s.get(k, 0.0) for s in samples) / len(samples):.4f}")
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main()
