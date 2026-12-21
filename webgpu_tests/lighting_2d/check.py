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
KIND is one of ref, order, cap, directional, lighten, stats, single_mix, ao, punch, nearest, subviewport, beam, shadow,
dust, beam_off.

The LightingEnvironment2D runs (env_*, ao_*, beam_*; board task 543) are checked against what the feature must give: the
ambient occlusion profile against its formula at known distances from an occluder, the picture with it off against the one
with no environment, a light's contribution unchanged by it, the first environment of a viewport winning, a beam against the
light texture's own falloff, cut by a wall, and the dust's stripes in it.
"""

import argparse
import json
import math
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
    "env_off": "env_base",
    "ao_two": "env_base",
    "ao_two_removed": "ao_on",
    "beam_env_off": "beam_wall_off",
    "beam_noenv": "beam_wall_off",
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
    elif args.mutate == "ao":
        img["ao_on"] = img["env_base"]
        expect_fail = "ambient occlusion profile"
    elif args.mutate == "punch":
        img["ao_lit"] = img["ao_on"]
        expect_fail = "lights punch through"
    elif args.mutate == "nearest":
        img["ao_two"] = img["ao_on"]
        expect_fail = "reference ao_two"
    elif args.mutate == "subviewport":
        img["ao_subviewport"] = img["ao_on"]
        expect_fail = "one environment per viewport"
    elif args.mutate == "beam":
        img["beam_plain"] = img["beam_plain_off"]
        expect_fail = "beam shape"
    elif args.mutate == "shadow":
        img["beam_wall"] = img["beam_plain"]
        expect_fail = "beam shadow"
    elif args.mutate == "dust":
        img["beam_dust"] = img["beam_plain"]
        expect_fail = "beam dust"
    elif args.mutate == "beam_off":
        img["beam_noenv"] = img["beam_wall"]
        expect_fail = "beams cost nothing"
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

    # --- LightingEnvironment2D (board task 543)
    def smoothstep(x):
        x = min(max(x, 0.0), 1.0)
        return x * x * (3 - 2 * x)

    def ao_samples(run):
        """(distance outside the square occluder, ratio of the run's pixel to the same pixel with no environment) along
        the right, top and left of the square (centre (320, 180), half 40, in screen pixels), and its diagonal."""
        out = []
        a = img[run].astype(float)
        b = img["env_base"].astype(float)
        for step in range(2, 62, 2):
            for name, (x, y) in {
                "right": (360 + step, 180),
                "left": (279 - step, 180),
                "top": (320, 139 - step),
                "diagonal": (360 + step // 2, 220 + step // 2),
            }.items():
                d = (step + 0.5) if name != "diagonal" else math.sqrt(2) * (step // 2 + 0.5)
                ratio = a[y, x].mean() / max(b[y, x].mean(), 1.0)
                out.append((name, d, ratio))
        return out

    def check_profile(run, label, radius=48.0):
        worst = 0.0
        where = ""
        for name, d, ratio in ao_samples(run):
            err = abs(ratio - smoothstep(d / radius))
            if err > worst:
                worst, where = err, f"{name} d={d:.1f} ratio {ratio:.3f} want {smoothstep(d / radius):.3f}"
        report(
            worst <= 0.12, label, f"worst error {worst:.3f} (<= 0.12, the field is a quarter size) at {where or 'none'}"
        )

    if have("env_base", "ao_on"):
        check_profile("ao_on", "ambient occlusion profile")
        a, b = img["ao_on"].astype(float), img["env_base"].astype(float)
        inside = a[180, 320].mean() / b[180, 320].mean()
        far = a[20, 600].mean() / b[20, 600].mean()
        report(
            abs(inside - 1) <= 0.02 and abs(far - 1) <= 0.02,
            "ambient occlusion extent",
            f"inside an occluder {inside:.3f}, far from any {far:.3f} (both 1)",
        )
    if have("env_base", "ao_zoom"):
        check_profile("ao_zoom", "ambient occlusion profile (camera zoom 2, radius in canvas units)")
    if have("env_base", "env_off"):
        d = diff(img["env_off"], img["env_base"])
        report(
            d.max() <= 1, "environment with nothing enabled", f"differs from no environment by up to {d.max()} (<= 1)"
        )
    if have("env_base", "lit", "ao_on", "ao_lit"):
        d = (img["ao_lit"].astype(int) - img["ao_on"].astype(int)) - (
            img["lit"].astype(int) - img["env_base"].astype(int)
        )
        report(
            np.abs(d).max() <= 2,
            "lights punch through ambient occlusion",
            f"the light's own contribution differs with it on by up to {np.abs(d).max()} (<= 2)",
        )
    if have("ao_two", "env_base", "ao_two_removed", "ao_on"):
        d1 = diff(img["ao_two"], img["env_base"]).max()
        d2 = diff(img["ao_two_removed"], img["ao_on"]).max()
        report(
            d1 <= 1 and d2 <= 1,
            "first environment wins",
            f"two environments: {d1} off the first alone; first freed: {d2} off the second alone (both <= 1)",
        )
    if have("ao_subviewport", "env_base", "ao_on"):
        # The container starts at x = 420; the main viewport's own AO ends before it, and its halo around the wall starts at 392.
        right = diff(img["ao_subviewport"][:, 420:], img["env_base"][:, 420:]).max()
        left = diff(img["ao_subviewport"][:, :390], img["ao_on"][:, :390]).max()
        report(
            right <= 2 and left <= 1,
            "one environment per viewport",
            f"a SubViewport without one is {right} off the plain picture (<= 2); the main viewport {left} off the occluded one (<= 1)",
        )

    def beam_value(run, off, x, y=180):
        return float((img[run].astype(int) - img[off].astype(int))[y, x].mean())

    def falloff(x):
        # The fixture's light: a 128 px texture of (1 - d)^1.5 at scale 2.5 (half 160 px) at (260, 180), intensity 0.5.
        d = abs(x + 0.5 - 260) / 160.0
        return 127.5 * max(1.0 - d, 0.0) ** 1.5

    if have("beam_plain", "beam_plain_off"):
        worst, where = 0.0, ""
        for x in list(range(100, 421, 20)) + [30, 60, 450, 520]:
            err = abs(beam_value("beam_plain", "beam_plain_off", x) - falloff(x))
            if err > worst:
                worst, where = err, f"x={x}: {beam_value('beam_plain', 'beam_plain_off', x):.1f} want {falloff(x):.1f}"
        report(
            worst <= 5,
            "beam shape",
            f"worst error against the light's own falloff {worst:.1f} (<= 5) at {where or 'none'}",
        )
    if have("beam_wall", "beam_wall_off", "beam_plain", "beam_plain_off"):
        lit_side = beam_value("beam_wall", "beam_wall_off", 175)
        shadow = max(beam_value("beam_wall", "beam_wall_off", x) for x in (345, 360, 380))
        free = beam_value("beam_plain", "beam_plain_off", 345)
        report(
            lit_side > 30 and shadow <= 3 and free > 30,
            "beam shadow",
            f"beam at the light's left {lit_side:.1f}, behind the wall {shadow:.1f} (<= 3), the same spot with no wall {free:.1f}",
        )
    if have("beam_wall_off", "beam_env_off", "beam_noenv"):
        d1 = diff(img["beam_env_off"], img["beam_wall_off"]).max()
        d2 = diff(img["beam_noenv"], img["beam_wall_off"]).max()
        report(
            d1 <= 1 and d2 <= 1,
            "beams cost nothing without volumetric enabled",
            f"intensity 0.5 with volumetric off: {d1}, with no environment: {d2} off the picture without beams (both <= 1)",
        )
    ratio = None
    if have("beam_dust", "beam_plain", "beam_plain_off"):
        plain = (img["beam_plain"].astype(float) - img["beam_plain_off"].astype(float)).mean(axis=2)
        dust = (img["beam_dust"].astype(float) - img["beam_plain_off"].astype(float)).mean(axis=2)
        mask = plain > 40
        if not mask.any():
            report(False, "beam dust", "the plain beam draws nothing to compare the dust against")
            ratio = None
        else:
            ratio = dust[mask] / plain[mask]
    if ratio is not None and have("beam_dust", "beam_plain", "beam_plain_off"):
        lo, hi, mean = np.percentile(ratio, 5), np.percentile(ratio, 95), ratio.mean()
        report(
            lo < 0.7 and hi > 1.3 and abs(mean - 1) < 0.15,
            "beam dust",
            f"the dust stripes scale the beam by {lo:.2f} to {hi:.2f} (want below 0.7 and above 1.3) with mean {mean:.2f} (want 1 +- 0.15)",
        )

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
