#!/usr/bin/env python3
"""Error of each ray traced GI or AO arm against a reference arm, from the raw frames main.gd's gi and ao cases write.

    gi_metrics.py <frames dir> <width> <height> <reference arm> <arm> [<arm> ...] [--nogi <arm>] [--keep]

For each arm, against the reference (all in 0..1 per channel, mean over pixels and channels):
  still    the still picture after 120 frames from no history
  motion   the frames along the camera path, mean over frames
  flicker  how much the arm's change from one frame to the next differs from the reference's, mean over frames: an
           arm that shimmers, lags or swims scores higher even where its average is right
  edge     motion, only near the edges of the picture without indirect light (needs --nogi): where an upsample that
           ignores depth and normals bleeds light across a silhouette
  contact  motion, only near those edges where the effect itself is strong (the reference differs from nogi by over 0.04
           in luminance there): creases and the contact shadows of small things, which a half size filter blurs
and, once, the size of the effect itself (mean |reference - nogi|) to read the others against, and the share of pixels
each mask covers.
The raw frames are deleted afterwards unless --keep.
"""

import os
import sys

import numpy as np


def load(path, w, h):
    return np.fromfile(path, dtype=np.uint8).reshape(h, w, 3).astype(np.float32) / 255.0


def edge_mask(img):
    lum = img @ np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)
    gx = np.abs(np.diff(lum, axis=1, append=lum[:, -1:]))
    gy = np.abs(np.diff(lum, axis=0, append=lum[-1:, :]))
    edges = (gx + gy) > 0.04
    # Widen by three pixels: an upsample's bleed sits next to the silhouette, not on it.
    out = edges.copy()
    for _ in range(3):
        grown = out.copy()
        grown[1:, :] |= out[:-1, :]
        grown[:-1, :] |= out[1:, :]
        grown[:, 1:] |= out[:, :-1]
        grown[:, :-1] |= out[:, 1:]
        out = grown
    return out


def luminance(img):
    return img @ np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)


def frames_of(d, arm):
    names = sorted(
        n for n in os.listdir(d) if n.startswith(arm + "_") and n.endswith(".raw") and not n.endswith("_still.raw")
    )
    return [os.path.join(d, n) for n in names if n[len(arm) + 1 : -4].isdigit()]


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    keep = "--keep" in sys.argv
    nogi = None
    if "--nogi" in sys.argv:
        nogi = sys.argv[sys.argv.index("--nogi") + 1]
        args.remove(nogi)
    d, w, h, ref = args[0], int(args[1]), int(args[2]), args[3]
    arms = args[4:]

    ref_still = load(os.path.join(d, ref + "_still.raw"), w, h)
    ref_frames = [load(p, w, h) for p in frames_of(d, ref)]
    mask = None
    contact = None
    if nogi is not None:
        nogi_still = load(os.path.join(d, nogi + "_still.raw"), w, h)
        print(f"GIMETRIC indirect={np.mean(np.abs(ref_still - nogi_still)):.5f}")
        masks = [edge_mask(load(p, w, h)) for p in frames_of(d, nogi)]
        print(f"GIMETRIC edge_fraction={np.mean([m.mean() for m in masks]):.4f}")
        mask = masks
        nogi_frames = [load(p, w, h) for p in frames_of(d, nogi)]
        contact = [
            m & (np.abs(luminance(r) - luminance(n)) > 0.04) for m, r, n in zip(masks, ref_frames, nogi_frames)
        ]
        print(f"GIMETRIC contact_fraction={np.mean([c.mean() for c in contact]):.4f}")

    for arm in arms:
        still = load(os.path.join(d, arm + "_still.raw"), w, h)
        frames = frames_of(d, arm)
        n = min(len(frames), len(ref_frames))
        motion = []
        flicker = []
        edge = []
        contact_err = []
        prev_err = None
        for t in range(n):
            err = load(frames[t], w, h) - ref_frames[t]
            motion.append(np.mean(np.abs(err)))
            if mask is not None and t < len(mask):
                edge.append(np.mean(np.abs(err)[mask[t]]))
            if contact is not None and t < len(contact) and contact[t].any():
                contact_err.append(np.mean(np.abs(err)[contact[t]]))
            if prev_err is not None:
                flicker.append(np.mean(np.abs(err - prev_err)))
            prev_err = err
        print(
            f"GIMETRIC arm={arm} still={np.mean(np.abs(still - ref_still)):.5f} motion={np.mean(motion) if motion else -1:.5f} flicker={np.mean(flicker) if flicker else -1:.5f} edge={np.mean(edge) if edge else -1:.5f} contact={np.mean(contact_err) if contact_err else -1:.5f}"
        )

    if not keep:
        for n in os.listdir(d):
            if n.endswith(".raw"):
                os.remove(os.path.join(d, n))


if __name__ == "__main__":
    main()
