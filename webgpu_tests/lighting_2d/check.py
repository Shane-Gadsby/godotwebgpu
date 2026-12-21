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
KIND is one of ref, order, cap, directional, lighten, stats, single_mix, contact_width, contact_fixed, contact_leak,
contact_post, contact_directional.

The contact_* runs (contact-hardening shadows, board task 541) are checked twice: against stored pictures like every other run,
and against the geometry of their fixture (contact_checks()), which is what says the penumbra is the right width.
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

# The contact-hardening fixtures (project/main.gd). scene_contact: a light at (40, 180) and a wedge whose front face is at x = 100 (axis
# distance 60 from the light) and ends at y = 150, so the edge of the shadow is the ray y = 180 - 0.5 * (x - 40), the blocker is 60 away
# all along it, and the floor is flat white, so a pixel's value is the fraction of the light that reaches it. scene_contact_post: a
# 16 x 16 post at (200, 180) in front of a light at (60, 180).
LIGHT = (40.0, 180.0)
BLOCKER = 60.0
EDGE_SLOPE = 0.5
CONTACT_COLUMNS = [
    110,
    130,
    160,
    200,
    240,
    280,
    320,
]  # penumbrae from 0.17 to 4.7 of the blocker's distance, in front of the light
# [source size, softness max] of each run: the penumbra is source * (d_r - d_b) / d_b wide on each side, at most softness_max and 4 * source.
CONTACT_RUNS = {
    "contact_r4": (4.0, 64.0),
    "contact_r8": (8.0, 64.0),
    "contact_r16": (16.0, 64.0),
    "contact_capped": (16.0, 12.0),
}
POST_LIGHT = (60.0, 180.0)
POST_FRONT = 192.0  # the post's front face
POST_HALF = 8.0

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


def contact_aligned_profile(image, column, span, half=3):
    """The lit fraction down the picture, averaged over the 2 * half + 1 columns around `column` and lined up on the shadow's edge:
    returns the offsets below the edge (in rows) and the fraction at them, None where an offset left the picture."""
    offsets = np.arange(-span, span + 0.01, 0.5)
    total = np.zeros(len(offsets))
    rows = np.arange(image.shape[0]) + 0.5
    for c in range(column - half, column + half + 1):
        centre = LIGHT[1] - EDGE_SLOPE * (c + 0.5 - LIGHT[0])
        values = image[:, c, 0].astype(float)
        lit = max(float(np.median(values[-20:])), 1.0)  # the bottom rows are far below the edge
        total += np.interp(centre + offsets, rows, np.clip(values / lit, 0.0, 1.0), left=np.nan, right=np.nan)
    profile = total / (2 * half + 1)
    return (offsets, profile) if not np.isnan(profile).any() else (None, None)


def ramp_half_width(offsets, profile):
    """Half the width of a transition from 0 to 1 (a ramp of half width w has the integral of p * (1 - p) equal to w / 3) and the
    offset of its middle (where the fraction is a half), in rows."""
    width = 3.0 * np.trapezoid(profile * (1.0 - profile), offsets)
    middle = np.trapezoid(1.0 - profile, offsets) - offsets[-1]
    return width, middle


def expected_half_width(column, source, softness_max):
    d_r = column + 0.5 - LIGHT[0]
    return min(source * (d_r - BLOCKER) / BLOCKER, softness_max, 4.0 * source)


def contact_widths(image, source, softness_max):
    """[(column, d_r, expected, measured half width, middle)] for the columns of the fixture whose penumbra is all in the picture."""
    rows = []
    for column in CONTACT_COLUMNS:
        d_r = column + 0.5 - LIGHT[0]
        want = expected_half_width(column, source, softness_max)
        span = max(3.0 * want + 6.0, 10.0)
        offsets, profile = contact_aligned_profile(image, column, span)
        if offsets is None:
            continue
        width, middle = ramp_half_width(offsets, profile)
        rows.append((column, d_r, want, width, middle))
    return rows


def contact_leaks(image, source, softness_max):
    """(lit pixels deep in the umbra, dark pixels in the open) of a contact fixture picture: each side of the penumbra, 4 rows away
    from it, must be all shadow and all light."""
    umbra = 0
    open_floor = 0
    for column in range(101, 400):
        d_r = column + 0.5 - LIGHT[0]
        centre = LIGHT[1] - EDGE_SLOPE * d_r
        reach = expected_half_width(column, source, softness_max) + 4.0
        top = int(centre - reach)
        bottom = int(centre + reach) + 1
        if top > 0:
            umbra += int((image[:top, column, 0] > 0.01 * 255).sum())
        if bottom < image.shape[0]:
            open_floor += int((image[bottom:, column, 0] < 0.99 * 255).sum())
    return umbra, open_floor


def post_widths(image):
    """[(column, expected, measured, d_r)] half widths of the upper edge of the post's shadow, from the aligned profile."""
    rows = np.arange(image.shape[0]) + 0.5
    out = []
    for column in (230, 270, 310, 350):
        d_r = column + 0.5 - POST_LIGHT[0]
        d_b = POST_FRONT - POST_LIGHT[0]
        want = min(8.0 * (d_r - d_b) / d_b, 32.0)
        span = want * 1.5 + 3.0  # the other edge of the shadow is further than this
        offsets = np.arange(-span, span + 0.01, 0.5)
        total = np.zeros(len(offsets))
        for c in range(column - 3, column + 4):
            edge = POST_LIGHT[1] - POST_HALF * (c + 0.5 - POST_LIGHT[0]) / d_b
            total += np.interp(edge + offsets, rows, np.clip(image[:, c, 0] / 255.0, 0, 1))
        width, _ = ramp_half_width(offsets, total / 7.0)
        out.append((column, want, width, d_r))
    return out


def contact_checks(img, mutate):
    """Contact-hardening shadows against the geometry of their fixtures (see CONTACT_RUNS and the post)."""
    for name, (source, softness_max) in CONTACT_RUNS.items():
        if name not in img:
            continue
        image = img[name]
        held_to = source  # the light size the picture is held to
        if name == "contact_r8" and mutate == "contact_width":
            held_to = source * 1.5  # a formula the shader does not follow
        if name == "contact_r8" and mutate == "contact_fixed" and "contact_pcf13" in img:
            image = img["contact_pcf13"]  # a kernel of one width everywhere
        if name == "contact_r8" and mutate == "contact_leak":
            image = image.copy()
            image[20:24, 200:204] = 255  # a patch of light in the umbra
        rows = [
            (column, d_r, expected_half_width(column, held_to, softness_max), width, middle)
            for (column, d_r, _, width, middle) in contact_widths(image, held_to, softness_max)
        ]
        report(
            len(rows) >= 4,
            "contact columns " + name,
            f"{len(rows)} of {len(CONTACT_COLUMNS)} columns have the whole penumbra in the picture (>= 4)",
        )
        # Within a texel of the atlas (d_r / 256 across) and half a pixel, or 8 percent of the width.
        off = [abs(w - x) - max(0.5 + d / 256.0, 0.08 * x) for (_, d, x, w, _) in rows]
        detail = ", ".join(f"{c}:{w:.1f}/{x:.1f}" for (c, _, x, w, _) in rows)
        report(
            max(off, default=1.0) <= 0,
            "contact penumbra width " + name,
            "measured/geometry half width in px per column: " + detail,
        )
        shift = max((abs(m) for (_, _, _, _, m) in rows), default=99.0)
        report(
            shift <= 1.0,
            "contact penumbra centre " + name,
            f"the middle of the penumbra is at most {shift:.2f} rows from the geometric edge (<= 1)",
        )
        umbra, open_floor = contact_leaks(image, held_to, softness_max)
        report(
            umbra == 0 and open_floor == 0,
            "contact leaks " + name,
            f"{umbra} lit pixels deep in the umbra, {open_floor} dark ones in the open floor (both 0)",
        )
    if "contact_r8" in img:
        widths = [w for (_, _, _, w, _) in contact_widths(img["contact_r8"], *CONTACT_RUNS["contact_r8"])]
        report(
            len(widths) >= 4 and all(b > a for a, b in zip(widths, widths[1:])),
            "contact penumbra grows",
            "the penumbra widens at every column further from the occluder: " + ", ".join(f"{w:.1f}" for w in widths),
        )
        report(
            len(widths) >= 4 and widths[0] < 2.0 and widths[-1] > 8.0 * widths[0],
            "contact hardening",
            f"{widths[0]:.1f} px next to the occluder against {widths[-1]:.1f} px further away (< 2, and 8 times more)",
        )
    if "contact_point" in img:
        rows = contact_widths(img["contact_point"], 0.0, 64.0)
        worst = max((w for (_, _, _, w, _) in rows), default=99.0)
        report(
            len(rows) >= 4 and worst <= 1.3,
            "contact point source",
            f"a light of size 0 casts hard shadows: the widest edge is {worst:.2f} px (<= 1.3)",
        )
    if "contact_pcf13" in img:
        rows = contact_widths(img["contact_pcf13"], 0.0, 64.0)
        ratio = [w / d for (_, d, _, w, _) in rows]
        report(
            len(rows) >= 4 and max(ratio) / min(ratio) < 1.4 and max(ratio) > 0.01,
            "pcf13 control",
            "PCF13's width is a fixed share of the distance to the light, not of the distance to the occluder: "
            + ", ".join(f"{r:.4f}" for r in ratio),
        )
    if "contact_post" in img:
        image = img["contact_post"]
        if mutate == "contact_post":
            image = image.copy()
            image[179:182, 214:218] = 200  # a gap of light right behind the post
        behind = image[int(POST_LIGHT[1] - 6) : int(POST_LIGHT[1] + 6), int(POST_FRONT + 18) : 400, 0]
        lit = int((behind > 0.02 * 255).sum())
        report(
            lit == 0,
            "contact post: no light behind it",
            f"the strip of umbra behind the post (12 rows) has {lit} lit pixels (0)",
        )
        rows = post_widths(image)
        okay = all(abs(w - x) <= max(0.5 + d / 256.0, 0.08 * x) for (_, x, w, d) in rows)
        report(
            okay,
            "contact post penumbra",
            "measured/geometry half width of the post's shadow edge in px per column: "
            + ", ".join(f"{c}:{w:.1f}/{x:.1f}" for (c, x, w, _) in rows),
        )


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
    elif args.mutate in ("contact_width", "contact_fixed", "contact_leak", "contact_post"):
        expect_fail = {
            "contact_width": "contact penumbra width contact_r8",
            "contact_fixed": "contact penumbra width contact_r8",
            "contact_leak": "contact leaks contact_r8",
            "contact_post": "contact post: no light",
        }[args.mutate]
    elif args.mutate == "contact_directional" and "contact_directional" in img:
        img["contact_directional"] = np.clip(img["contact_directional"] + 4, 0, 255)
        expect_fail = "contact filter on a directional light"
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

    contact_checks(img, args.mutate)
    if have("contact_directional", "contact_directional_pcf13"):
        d = diff(img["contact_directional"], img["contact_directional_pcf13"])
        report(
            d.max() <= 1,
            "contact filter on a directional light",
            f"a DirectionalLight2D with the contact filter draws what PCF13 draws (differs by up to {d.max()}, <= 1)",
        )
    if have("contact_scene", "contact_scene_pcf13"):
        d = diff(img["contact_scene"], img["contact_scene_pcf13"])
        report(
            d.max() > 20,
            "contact filter changes the picture",
            f"the room under the contact filter differs from PCF13 by up to {d.max()} (> 20)",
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
