#!/usr/bin/env python3
"""Error of each ray traced GI or AO arm against a reference arm, from the raw frames main.gd's gi and ao cases write.

    gi_metrics.py <frames dir> <width> <height> <reference arm> <arm> [<arm> ...] [--nogi <arm>] [--mask <arm>] [--keep]

For each arm, against the reference (all in 0..1 per channel, mean over pixels and channels):
  still    the still picture after 120 frames from no history
  motion   the frames along the camera path, mean over frames
  flicker  how much the arm's change from one frame to the next differs from the reference's, mean over frames: an
           arm that shimmers, lags or swims scores higher even where its average is right
  edge     motion, only near the edges of the picture without indirect light (needs --nogi): where an upsample that
           ignores depth and normals bleeds light across a silhouette
  contact  motion, only near those edges where the effect itself is strong (the reference differs from nogi by over 0.04
           in luminance there): creases and the contact shadows of small things, which a half size filter blurs
  bias     motion, the mean signed luminance difference (arm minus reference) over those contact pixels: an arm that is
           lighter or darker throughout, which noise alone averages out of
  stillcontact  the still picture's error over its own contact pixels
  stillbias     the still picture's mean signed luminance difference over them
The still is the mean of <arm>_still.raw and any <arm>_stillNN.raw (main.gd's --stills).
--rmap <arm> (the refl case's roughness map arm) also prints, per roughness band 0.05 wide on the floor, the motion
error there (GIBIN lines), and --bands a,b,c narrows those to the given lower edges.
--mask <arm> takes the contact pixels from that arm's difference from nogi instead of the reference's, so several
comparisons with different references share one mask.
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


def load_still(d, arm, w, h):
    """The arm's still, averaged with the extra held frames main.gd's --stills writes (<arm>_stillNN.raw)."""
    names = [arm + "_still.raw"] + sorted(
        n
        for n in os.listdir(d)
        if n.startswith(arm + "_still") and n[len(arm) + 6 : -4].isdigit() and n.endswith(".raw")
    )
    return np.mean([load(os.path.join(d, n), w, h) for n in names], axis=0)


def frames_of(d, arm):
    names = sorted(
        n for n in os.listdir(d) if n.startswith(arm + "_") and n.endswith(".raw") and not n.endswith("_still.raw")
    )
    return [os.path.join(d, n) for n in names if n[len(arm) + 1 : -4].isdigit()]


def main():
    keep = "--keep" in sys.argv
    options = {}
    args = []
    argv = sys.argv[1:]
    i = 0
    while i < len(argv):
        if argv[i] in ("--nogi", "--mask", "--rmap", "--bands"):
            options[argv[i]] = argv[i + 1]
            i += 2
            continue
        if not argv[i].startswith("--"):
            args.append(argv[i])
        i += 1
    d, w, h, ref = args[0], int(args[1]), int(args[2]), args[3]
    arms = args[4:]
    nogi = options.get("--nogi")
    mask_arm = options.get("--mask")
    rmap = None
    if "--rmap" in options:
        rmap = []
        for p in frames_of(d, options["--rmap"]):
            img = load(p, w, h)
            # The floor is grey (its roughness), everything else red, the background blue.
            grey = (np.abs(img[..., 0] - img[..., 1]) < 0.02) & (np.abs(img[..., 1] - img[..., 2]) < 0.02)
            rmap.append(np.where(grey, img[..., 1], -1.0))
    bands = [round(0.05 * k, 2) for k in range(20)]
    if "--bands" in options:
        bands = [float(b) for b in options["--bands"].split(",")]

    ref_still = load_still(d, ref, w, h)
    ref_frames = [load(p, w, h) for p in frames_of(d, ref)]
    mask = None
    contact = None
    still_contact = None
    if nogi is not None:
        nogi_still = load_still(d, nogi, w, h)
        print(f"GIMETRIC indirect={np.mean(np.abs(ref_still - nogi_still)):.5f}")
        masks = [edge_mask(load(p, w, h)) for p in frames_of(d, nogi)]
        print(f"GIMETRIC edge_fraction={np.mean([m.mean() for m in masks]):.4f}")
        mask = masks
        nogi_frames = [load(p, w, h) for p in frames_of(d, nogi)]
        mask_still = ref_still
        mask_frames = ref_frames
        if mask_arm is not None:
            mask_still = load_still(d, mask_arm, w, h)
            mask_frames = [load(p, w, h) for p in frames_of(d, mask_arm)]
        contact = [m & (np.abs(luminance(r) - luminance(n)) > 0.04) for m, r, n in zip(masks, mask_frames, nogi_frames)]
        print(f"GIMETRIC contact_fraction={np.mean([c.mean() for c in contact]):.4f}")
        still_contact = edge_mask(nogi_still) & (np.abs(luminance(mask_still) - luminance(nogi_still)) > 0.04)

    for arm in arms:
        still = load_still(d, arm, w, h)
        frames = frames_of(d, arm)
        n = min(len(frames), len(ref_frames))
        motion = []
        flicker = []
        edge = []
        contact_err = []
        bias = []
        band_sum = {b: 0.0 for b in bands}
        band_n = {b: 0 for b in bands}
        prev_err = None
        for t in range(n):
            err = load(frames[t], w, h) - ref_frames[t]
            motion.append(np.mean(np.abs(err)))
            if mask is not None and t < len(mask):
                edge.append(np.mean(np.abs(err)[mask[t]]))
            if contact is not None and t < len(contact) and contact[t].any():
                contact_err.append(np.mean(np.abs(err)[contact[t]]))
                bias.append(np.mean(luminance(err)[contact[t]]))
            if rmap is not None and t < len(rmap):
                e = np.mean(np.abs(err), axis=2)
                for b in bands:
                    sel = (rmap[t] >= b) & (rmap[t] < b + 0.05)
                    band_sum[b] += float(e[sel].sum())
                    band_n[b] += int(sel.sum())
            if prev_err is not None:
                flicker.append(np.mean(np.abs(err - prev_err)))
            prev_err = err
        still_err = np.abs(still - ref_still)
        has_still_contact = still_contact is not None and still_contact.any()
        still_contact_err = np.mean(still_err[still_contact]) if has_still_contact else -1
        still_bias = np.mean(luminance(still - ref_still)[still_contact]) if has_still_contact else 0
        print(
            f"GIMETRIC arm={arm} still={np.mean(still_err):.5f} motion={np.mean(motion) if motion else -1:.5f} flicker={np.mean(flicker) if flicker else -1:.5f} edge={np.mean(edge) if edge else -1:.5f} contact={np.mean(contact_err) if contact_err else -1:.5f} bias={np.mean(bias) if bias else 0:.5f} stillcontact={still_contact_err:.5f} stillbias={still_bias:.5f}"
        )
        if rmap is not None:
            for b in bands:
                if band_n[b] > 0:
                    print(f"GIBIN arm={arm} band={b:.2f} err={band_sum[b] / band_n[b]:.5f} pixels={band_n[b]}")

    if not keep:
        for n in os.listdir(d):
            if n.endswith(".raw"):
                os.remove(os.path.join(d, n))


if __name__ == "__main__":
    main()
