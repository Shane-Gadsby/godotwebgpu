#!/usr/bin/env python3
"""Checks one render of the 2D lighting fixture (project/main.gd) against the stored references and against each other.

    check.py <render dir> --refs <refs/<renderer> dir> [--tol N] [--web] [--mutate KIND]

The render dir holds <run>.png for every run of project/main.gd and stats.json. Three kinds of check:

* reference: a run against the stored image of the same run, made by an engine that predates the fork's 2D lighting
  work for every "legacy" run (so those prove an existing scene renders the same pixels), and by this tree's engine,
  checked by eye, for the runs of the new features. Native: at most --tol (1) per channel. --web (a real-GPU WebGPU
  render against the native Forward+ reference): a mean and a maximum bound, since two GPUs round differently.
* relational: what a feature must do whatever the pixels are (the same scene in two creation orders is the same
  picture with the order-independent blend and a different one without it, and so on).
* stats: the count of lights dropped per frame.

--mutate KIND breaks one input on purpose and exits 0 only if the check that guards it fails: it proves the check can.
KIND is one of ref, order, cap, directional, lighten, stats, single_mix.
"""

import argparse
import json
import os
import sys

import numpy as np
from PIL import Image

# Runs compared with the stored image of another run: engine defaults and legacy settings agree whenever no item has
# more than 15 lights.
SAME_AS = {
    "lights12_default": "lights12",
    "shadows_default": "shadows",
    "normal_default": "normal",
    "blend_modes_default": "blend_modes",
    "directional_default": "directional",
}
# A run's expected count of lights dropped (everything else: 0). One item reached by 24 lights drops 9.
DROPPED = {"over_cap_list": 9, "over_cap": 9}

failed = 0
failures: list[str] = []


def report(ok, name, detail):
    global failed
    print(("PASS " if ok else "FAIL ") + name + ": " + detail)
    if not ok:
        failed += 1
        failures.append(name)


def load(directory, name):
    path = os.path.join(directory, name + ".png")
    if not os.path.exists(path):
        return None
    return np.asarray(Image.open(path).convert("RGB")).astype(np.int16)


def diff(a, b):
    return np.abs(a - b).max(axis=2)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("render")
    ap.add_argument("--refs", required=True)
    ap.add_argument("--tol", type=int, default=1)
    ap.add_argument("--web", action="store_true")
    ap.add_argument("--mutate", default="")
    ap.add_argument("--only", default="")
    args = ap.parse_args()

    names = [f[:-4] for f in sorted(os.listdir(args.render)) if f.endswith(".png")]
    img = {n: load(args.render, n) for n in names}
    stats = json.load(open(os.path.join(args.render, "stats.json")))
    selected = set(args.only.split(",")) if args.only else None

    # --- mutations: one broken input per guard.
    expect_fail = None
    if args.mutate == "ref":
        broken = img["lights12"].copy()
        broken[40:80, 40:80] = np.clip(broken[40:80, 40:80] + 3, 0, 255)
        img["lights12"] = broken
        expect_fail = "reference lights12"
    elif args.mutate == "order":
        img["blend_modes_oi"], img["blend_modes_rev_oi"] = img["blend_modes"], img["blend_modes_rev"]
        expect_fail = "order independent"
    elif args.mutate == "cap":
        img["over_cap"] = img["over_cap_list"]
        expect_fail = "light selection"
    elif args.mutate == "directional":
        img["directional_mask"] = img["directional"]
        expect_fail = "directional mask"
    elif args.mutate == "lighten":
        img["lighten"] = img["lighten_add"]
        expect_fail = "lighten"
    elif args.mutate == "stats":
        for n in stats:
            stats[n]["dropped"] = 0
        expect_fail = "dropped"
    elif args.mutate == "single_mix":
        img["blend_single_oi"] = img["blend_single"].copy()
        img["blend_single_oi"][100:200, 100:200] = np.clip(img["blend_single_oi"][100:200, 100:200] + 4, 0, 255)
        expect_fail = "single mix"

    # --- reference checks
    for n in names:
        if selected and n not in selected:
            continue
        ref_name = SAME_AS.get(n, n)
        ref = load(args.refs, ref_name)
        label = "reference " + n
        if ref is None:
            report(False, label, "no reference " + ref_name + ".png in " + args.refs)
            continue
        if ref.shape != img[n].shape:
            report(False, label, f"size {img[n].shape} against {ref.shape}")
            continue
        d = diff(img[n], ref)
        if args.web:
            ok = d.mean() <= 0.5 and d.max() <= 8
            report(ok, label, f"mean {d.mean():.3f} max {d.max()} (web: mean <= 0.5, max <= 8)")
        else:
            report(
                d.max() <= args.tol,
                label,
                f"max {d.max()}, {int((d > args.tol).sum())} pixels off by more than {args.tol}",
            )

    # --- relational checks
    def have(*ns):
        return all(n in img for n in ns)

    if have("blend_modes", "blend_modes_rev", "blend_modes_oi", "blend_modes_rev_oi"):
        legacy = diff(img["blend_modes"], img["blend_modes_rev"])
        report(
            legacy.max() > 8,
            "order dependence (legacy)",
            f"creation order changes the picture by up to {legacy.max()}",
        )
        oi = diff(img["blend_modes_oi"], img["blend_modes_rev_oi"])
        report(
            oi.max() <= 1, "order independent blend", f"creation order changes the picture by up to {oi.max()} (<= 1)"
        )
        changed = diff(img["blend_modes"], img["blend_modes_oi"])
        report(
            changed.max() > 8,
            "order independent blend changes a scene that depended on order",
            f"up to {changed.max()}",
        )
    if have("blend_single", "blend_single_oi"):
        d = diff(img["blend_single"], img["blend_single_oi"])
        report(
            d.max() <= 1,
            "single mix light",
            f"the order independent blend of one Mix light differs from the old one by up to {d.max()} (<= 1)",
        )

    if have("over_cap", "over_cap_list"):
        b_imp = img["over_cap"].mean()
        b_list = img["over_cap_list"].mean()
        report(
            b_imp > b_list * 1.1,
            "light selection",
            f"importance mean {b_imp:.1f} against list order {b_list:.1f} (the strongest lights are listed last)",
        )

    if have("directional", "directional_default", "directional_mask"):
        half = img["directional"].shape[1] // 2
        left = diff(img["directional_mask"][:, :half], img["directional"][:, :half]).max()
        right = img["directional"][:, half:].astype(float) - img["directional_mask"][:, half:].astype(float)
        report(
            left <= 1,
            "directional mask (items that match)",
            f"the left half, whose items answer to the light, differs by up to {left} (<= 1)",
        )
        report(
            right.min() >= -1 and right.mean() > 3,
            "directional mask",
            f"the right half is darker by {right.mean():.1f} on average (items that do not match get no sun)",
        )

    if have("lighten", "lighten_add", "lighten_oi"):
        delta = img["lighten_add"].astype(int) - img["lighten"].astype(int)
        report(
            delta.min() >= -1 and delta.max() > 20,
            "lighten",
            f"never brighter than Add (min {delta.min()}), darker by up to {delta.max()} where lights overlap",
        )
        d = diff(img["lighten"], img["lighten_oi"])
        report(d.max() <= 1, "lighten (order independent)", f"differs from the inline blend by up to {d.max()} (<= 1)")

    # --- stats
    for n, s in sorted(stats.items()):
        want = DROPPED.get(n, 0)
        report(s["dropped"] == want, "dropped " + n, "{} lights dropped (expected {})".format(s["dropped"], want))

    if args.mutate:
        # Exit 0 only when the guard for this mutation is among the failures.
        caught = any(expect_fail in f for f in failures)
        print("mutation {} {}".format(args.mutate, "was caught" if caught else "was NOT caught"))
        return 0 if caught else 1
    print("ALL PASSED" if not failed else f"{failed} FAILED")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
