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
KIND is one of bias (with --parity), ref, order, cap, directional, lighten, stats, single_mix, ao, punch, nearest, subviewport, beam, shadow,
dust, beam_shape, beam_off, beam_energy, beam_energy_leak, contact_width, contact_fixed, contact_leak, contact_post, contact_noise, contact_steps, contact_seam,
contact_directional, emission_energy, emission_texel, emission_shader, emission_tex, emission_alpha, emission_leak,
emission_lit, tiled_off, tiled_drop, tiled_nodrop, tiled_cap, tiled_scene, tiled_mask, tiled_z, tiled_stats.

The LightingEnvironment2D runs (env_*, ao_*, beam_*; board task 543) are checked against what the feature must give: the
ambient occlusion profile against its formula at known distances from an occluder, the picture with it off against the one
with no environment, a light's contribution unchanged by it, the first environment of a viewport winning, a beam against the
light texture's own falloff, cut by a wall, and the dust's stripes in it.

The emission_* runs (EMISSION and CanvasTexture.emission_texture, board task 542) are checked against the formula: a swatch's
emission is added to its color after lighting, so with and without emission the picture differs by exactly emission x alpha
over the swatch and by nothing anywhere else, in a dark scene and under CanvasModulate and a light alike (emission_checks()).

The contact_* runs (contact-hardening shadows, board task 541) are checked twice: against stored pictures like every other run,
and against the geometry of their fixture (contact_checks()), which is what says the penumbra is the right width.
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
    # The beam that follows its light's energy (task 571): a light whose energy changes (or whose toggle is set) after it has rendered
    # draws what a light made that way draws.
    "beam_en_live_energy": "beam_en_use",
    "beam_en_live_toggle": "beam_en_use",
    # Tiled lights (task 546) draw a scene that has at most 15 lights per item as the per-item lists do, bit for bit.
    "tiled_lights12": "lights12",
    "tiled_shadows": "shadows",
    "tiled_normal": "normal",
    "tiled_blend_modes": "blend_modes",
    "tiled_directional": "directional",
    "tiled_directional_mask": "directional_mask",
    "tiled_lighten": "lighten",
    "masks_tiled": "masks_off",
    "tiled_ao": "ao_lit",
    "tiled_beam": "beam_wall",
}
# Lit runs whose mean signed difference from --parity's references is bounded (in 8 bit levels). Not the blend modes and
# Lighten: there RGB10_A2 itself differs from RGBA8 by up to +0.16.
BIAS_RUNS = ("lights12", "normal", "shadows")
BIAS = 0.1
# A run's expected count of lights dropped (everything else: 0). One item reached by 24 lights drops 9.
DROPPED = {"over_cap_list": 9, "over_cap": 9, "dense_off": 25, "overflow_off": 55}
# With tiled lights nothing drops past the per-item limit: the dense scene drops none, and the overflow scene (70 lights on
# one spot, 64 fit in a tile) drops its 6 weakest from each tile (a multiple of 6, at least 6).
DROPPED_TILED = {"dense_tiled": 0}

# The tiled fixtures (project/main.gd scene_dense): a flat 0.6 item under CanvasModulate 0.1, lights of a 128 px texture, white,
# at a scale of 3 (the texture's value at a texel is pow(1 - distance from the centre over 64, 1.5)).
DENSE_LIGHTS = [(40 + (i % 8) * 80, 45 + (i // 8) * 67.5, 0.15, 3.0) for i in range(40)]
OVERFLOW_ALL = [(320.0, 180.0, 0.02 if i >= 64 else 0.01, 3.0) for i in range(70)]
OVERFLOW_KEPT = [(320.0, 180.0, 0.02, 3.0)] * 6 + [(320.0, 180.0, 0.01, 3.0)] * 58
OVERFLOW_STRONGEST_15 = [(320.0, 180.0, 0.02, 3.0)] * 6 + [(320.0, 180.0, 0.01, 3.0)] * 9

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
    from it, must be all shadow and all light (from the fourth column on: the first three, next to the wedge's face, are the shadow map's own
    texel aliasing of a face seen edge-on, which every filter shows)."""
    umbra = 0
    open_floor = 0
    for column in range(104, 400):
        d_r = column + 0.5 - LIGHT[0]
        centre = LIGHT[1] - EDGE_SLOPE * d_r
        reach = expected_half_width(column, source, softness_max) + 4.0
        top = int(centre - reach)
        bottom = int(centre + reach) + 1
        if top > 0:
            umbra += int((image[:top, column, 0] > 0.02 * 255).sum())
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


def speckle(image, source, softness_max, columns=(130, 160, 200, 240)):
    """Mean absolute second difference down the rows of the penumbra, in lit fraction: 0 for a smooth ramp, large for dither."""
    total, count = 0.0, 0
    for column in columns:
        want = expected_half_width(column, source, softness_max)
        centre = LIGHT[1] - EDGE_SLOPE * (column + 0.5 - LIGHT[0])
        lit = max(float(np.median(image[-20:, column, 0])), 1.0)
        for c in (column - 1, column, column + 1):
            values = np.clip(image[:, c, 0] / lit, 0, 1)
            lo, hi = int(centre - want) + 2, int(centre + want) - 2
            if hi - lo < 6:
                continue
            seg = values[lo - 1 : hi + 2]
            total += float(np.abs(seg[:-2] - 2 * seg[1:-1] + seg[2:]).sum())
            count += hi - lo + 1
    return total / max(count, 1)


def steps(image, source, softness_max, columns=(130, 160, 200, 240)):
    """(largest jump between neighbouring rows, as a multiple of the ramp's mean slope; the largest fall against the ramp's direction)
    over the penumbra of each column, and the same along a row (moving away from the occluder at y = 100)."""
    worst_jump, worst_fall = 0.0, 0.0
    for column in columns:
        want = expected_half_width(column, source, softness_max)
        centre = LIGHT[1] - EDGE_SLOPE * (column + 0.5 - LIGHT[0])
        lit = max(float(np.median(image[-20:, column, 0])), 1.0)
        values = np.clip(image[:, column, 0] / lit, 0, 1)
        lo, hi = int(centre - want) - 3, int(centre + want) + 4
        seg = values[lo:hi]
        diff = np.diff(seg)
        slope = 0.5 / max(want, 0.5)
        worst_jump = max(worst_jump, float(diff.max()) / slope)
        worst_fall = max(worst_fall, float(-diff.min()))
    row = np.clip(image[100, 105:330, 0] / 255.0, 0, 1)  # shadow to light as the row leaves the occluder
    diff = np.diff(row)
    worst_fall = max(worst_fall, float(-diff.min()))
    return worst_jump, worst_fall, float(np.abs(diff).max())


def seam_arc(image, radius=200.0, centre=(200.0, 100.0), first=33.0, last=57.0, step=0.5):
    """The picture's red channel (lit fraction) along an arc around the light, every half pixel, bilinear."""
    values = []
    for angle in np.arange(math.radians(first), math.radians(last), step / radius):
        x = centre[0] + radius * math.cos(angle) - 0.5
        y = centre[1] + radius * math.sin(angle) - 0.5
        x0, y0 = int(math.floor(x)), int(math.floor(y))
        fx, fy = x - x0, y - y0
        patch = image[y0 : y0 + 2, x0 : x0 + 2, 0]
        values.append(
            patch[0, 0] * (1 - fx) * (1 - fy)
            + patch[0, 1] * fx * (1 - fy)
            + patch[1, 0] * (1 - fx) * fy
            + patch[1, 1] * fx * fy
        )
    values = np.asarray(values)
    return values / max(float(values[:4].mean()), 1.0)


def contact_checks(img, mutate):
    """Contact-hardening shadows against the geometry of their fixtures (see CONTACT_RUNS and the post)."""
    img = dict(img)
    if "contact_r8" in img and mutate == "contact_noise":  # a dither of the kind a few jittered taps leave
        rng = np.random.default_rng(1)
        img["contact_r8"] = np.clip(img["contact_r8"] + rng.uniform(-24, 24, img["contact_r8"].shape), 0, 255)
    if "contact_r8" in img and mutate == "contact_steps":  # a penumbra in 6 levels
        img["contact_r8"] = np.floor(img["contact_r8"] / 255.0 * 6.0) / 6.0 * 255.0
    if "contact_seam" in img and mutate == "contact_seam":  # the picture left of x = 330 a little brighter
        img["contact_seam"] = img["contact_seam"].copy()
        img["contact_seam"][:, :330] = np.clip(img["contact_seam"][:, :330] + 40, 0, 255)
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
        mine = speckle(img["contact_r8"], 8.0, 64.0)
        report(
            mine <= 0.006,
            "contact penumbra is smooth",
            f"mean second difference down the penumbra {mine:.4f} (<= 0.006; a smooth ramp is 0.002, the 7 tap jittered filter 0.135)",
        )
        jump, fall, row_jump = steps(img["contact_r8"], 8.0, 64.0)
        report(
            jump <= 2.0 and fall <= 0.02 and row_jump <= 0.12,
            "contact penumbra is continuous",
            f"largest step between neighbours {jump:.2f} times the ramp's slope (<= 2), largest fall {fall:.3f} (<= 0.02), largest step along a row away from the occluder {row_jump:.3f} (<= 0.12)",
        )
    if "contact_seam" in img:
        values = seam_arc(img["contact_seam"])
        rise = float(np.diff(values).max())
        step = float(np.abs(np.diff(values)).max())
        report(
            values[:4].min() > 0.9 and values[-4:].max() < 0.1 and rise <= 0.02 and step <= 0.08,
            "contact seam: continuous",
            f"along an arc through the shadow's edge where two sectors of the shadow map meet: from {values[:4].min():.2f} to "
            f"{values[-4:].max():.2f}, largest rise {rise:.3f} (<= 0.02), largest step {step:.3f} per half pixel (<= 0.08)",
        )
    if "contact_wall" in img:
        wall = img["contact_wall"][110:250, 126:330, 0]
        lit = int((wall > 0.02 * 255).sum())
        report(
            lit == 0,
            "contact wall: no light behind it",
            f"{lit} lit pixels in the umbra behind a wall 20 px from the light (0)",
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


# The emission fixture (project/main.gd, scene_emission): swatch i is 64 x 64 at (20 + 76 i, 100). What each adds on top of the picture
# without emission, as a color in 0..1, times the item's alpha: [region (x0, x1) inside the swatch, color].
EMISSION_Y = (108, 156)
EMISSION_SWATCHES = {
    "map left half": (1, (4, 28), (0.6, 0.3, 0.1)),
    "map right half (black texels)": (1, (36, 60), (0.0, 0.0, 0.0)),
    "map energy 0.5": (2, (4, 60), (0.3, 0.15, 0.05)),
    "shader EMISSION": (3, (4, 60), (0.0, 0.6, 0.0)),
    "shader over the map's default": (4, (4, 60), (0.4, 0.2, 0.2)),
    "alpha 0.5": (5, (4, 60), (0.3, 0.3, 0.3)),
    "EMISSION_TEXTURE": (6, (4, 60), (0.0, 0.5, 0.5)),
    "control": (0, (4, 60), (0.0, 0.0, 0.0)),
    "control after the others": (7, (4, 60), (0.0, 0.0, 0.0)),
}


def emission_region(image, swatch, span):
    x0 = 20 + 76 * swatch
    return image[EMISSION_Y[0] : EMISSION_Y[1], x0 + span[0] : x0 + span[1]].astype(float)


def emission_checks(img, mutate):
    """The picture with emission against the picture without it, in a dark scene and under ambient and a light."""
    for kind in ("dark", "lit"):
        on_name, off_name = "emission_" + kind, "emission_" + kind + "_off"
        if on_name not in img or off_name not in img:
            continue
        on, off = img[on_name].copy(), img[off_name]
        # Mutations: break the picture with emission in one place.
        if mutate == "emission_energy" and kind == "dark":
            x0 = 20 + 76 * 2  # the energy ignored: the map at 2 (twice its adding)
            on[100:164, x0 : x0 + 64] = np.clip(2 * on[100:164, x0 : x0 + 64] - off[100:164, x0 : x0 + 64], 0, 255)
        elif mutate == "emission_texel" and kind == "dark":
            on[100:164, 20 + 76 + 32 : 20 + 76 + 64] = on[100:164, 20 + 76 : 20 + 76 + 32]
        elif mutate == "emission_shader" and kind == "dark":
            on[100:164, 20 + 76 * 3 : 20 + 76 * 3 + 64] = off[100:164, 20 + 76 * 3 : 20 + 76 * 3 + 64]
        elif mutate == "emission_tex" and kind == "dark":
            on[100:164, 20 + 76 * 6 : 20 + 76 * 6 + 64] = off[100:164, 20 + 76 * 6 : 20 + 76 * 6 + 64]
        elif mutate == "emission_alpha" and kind == "dark":
            x0 = 20 + 76 * 5
            on[100:164, x0 : x0 + 64] = np.clip(
                on[100:164, x0 : x0 + 64] + (on[100:164, x0 : x0 + 64] - off[100:164, x0 : x0 + 64]), 0, 255
            )
        elif mutate == "emission_leak" and kind == "dark":
            x0 = 20 + 76 * 7
            on[100:164, x0 : x0 + 64] = np.clip(on[100:164, x0 : x0 + 64] + 12, 0, 255)
        elif mutate == "emission_lit" and kind == "lit":
            on = off.copy()
        for name, (swatch, span, color) in EMISSION_SWATCHES.items():
            got = (emission_region(on, swatch, span) - emission_region(off, swatch, span)).mean(axis=(0, 1)) / 255.0
            worst = np.abs(got - np.array(color)).max()
            report(
                worst <= 0.012,
                f"emission {kind}: {name}",
                f"adds ({got[0]:.3f}, {got[1]:.3f}, {got[2]:.3f}) want ({color[0]}, {color[1]}, {color[2]}) (<= 0.012 off)",
            )
        # Nothing outside the swatches that carry emission changes: not the controls (the second drawn after the emissive ones, in
        # the same batch order), not the clear color.
        rest = np.abs(on.astype(int) - off.astype(int))
        for i in range(1, 7):
            rest[100:164, 20 + 76 * i : 20 + 76 * i + 64] = 0
        report(
            rest.max() <= 1,
            f"emission {kind}: leaks nowhere",
            f"outside the six emissive swatches the picture changes by up to {rest.max()} (<= 1)",
        )
        # A swatch's pixels are flat inside a region: the map is sampled per texel with nearest filtering, so a stripe or ramp is a bug.
        flat = max(
            emission_region(on, swatch, span).std(axis=(0, 1)).max()
            for _, (swatch, span, _) in EMISSION_SWATCHES.items()
            if swatch in (2, 3, 4, 6)
        )
        if kind == "dark":
            report(
                flat <= 1.5,
                f"emission {kind}: flat swatches",
                f"the largest deviation inside a swatch is {flat:.2f} (<= 1.5)",
            )


def light_texture(size=128, power=1.5):
    """project/main.gd light_texture(size, power, false): rgb = pow(1 - d, power), 8 bit."""
    half = size * 0.5
    y, x = np.mgrid[0:size, 0:size]
    d = np.sqrt((x + 0.5 - half) ** 2 + (y + 0.5 - half) ** 2) / half
    return np.round(np.power(np.clip(1.0 - d, 0.0, 1.0), power) * 255.0) / 255.0


def dense_expected(lights, width=640, height=360, base=0.6, ambient=0.1):
    """What a flat item of colour `base` under CanvasModulate `ambient` shows when lit by white lights (x, y, energy, texture scale):
    base * ambient + base * the sum of energy x texture, in 8 bit levels."""
    tex = light_texture()
    size = tex.shape[0]
    ys, xs = np.mgrid[0:height, 0:width]
    xs = xs + 0.5
    ys = ys + 0.5
    total = np.zeros((height, width))
    for lx, ly, energy, scale in lights:
        u = (xs - (lx - size * scale * 0.5)) / (size * scale)
        v = (ys - (ly - size * scale * 0.5)) / (size * scale)
        inside = (u >= 0) & (u < 1) & (v >= 0) & (v < 1)
        fx = np.clip(u * size - 0.5, 0, size - 1)
        fy = np.clip(v * size - 0.5, 0, size - 1)
        x0 = np.floor(fx).astype(int)
        y0 = np.floor(fy).astype(int)
        x1 = np.minimum(x0 + 1, size - 1)
        y1 = np.minimum(y0 + 1, size - 1)
        wx = fx - x0
        wy = fy - y0
        sample = (tex[y0, x0] * (1 - wx) + tex[y0, x1] * wx) * (1 - wy) + (
            tex[y1, x0] * (1 - wx) + tex[y1, x1] * wx
        ) * wy
        total += np.where(inside, sample * energy, 0.0)
    return (base * ambient + base * total) * 255.0


def formula_error(image, expected):
    """(max, mean) of |picture - formula| over the picture's channels (the item is grey, so the three agree)."""
    err = np.abs(image.astype(float) - expected[:, :, None])
    return err.max(), err.mean()


def tiled_checks(img, stats, mutate):
    if "dense_tiled" in img and "dense_off" in img:
        want = dense_expected(DENSE_LIGHTS)
        t_max, t_mean = formula_error(img["dense_tiled"], want)
        o_max, o_mean = formula_error(img["dense_off"], want)
        report(
            t_max <= 3 and t_mean <= 1.0,
            "tiled lights: 40 lights match the formula",
            f"with tiled lights on, 40 lights over one item differ from ambient + the sum of the lights by up to {t_max:.1f} "
            f"(mean {t_mean:.2f}), at most 3 (1.0)",
        )
        report(
            o_max >= 15,
            "tiled lights off: the dense scene still drops lights",
            f"with the setting off the same scene differs from the formula by up to {o_max:.1f} (>= 15), it draws 15 lights per item",
        )
        gain = img["dense_tiled"].mean() - img["dense_off"].mean()
        report(
            gain > 5,
            "tiled lights add light",
            f"the tiled picture is {gain:.1f} levels brighter on average than the dropping one (> 5)",
        )
    if "overflow_tiled" in img and "overflow_off" in img:
        kept_max, kept_mean = formula_error(img["overflow_tiled"], dense_expected(OVERFLOW_KEPT))
        all_max, _ = formula_error(img["overflow_tiled"], dense_expected(OVERFLOW_ALL))
        top_max, _ = formula_error(img["overflow_off"], dense_expected(OVERFLOW_STRONGEST_15))
        report(
            kept_max <= 3 and kept_mean <= 1.0,
            "tiled lights: a full tile keeps the strongest 64",
            f"70 lights on one spot with the weakest six dropped per tile match the formula to {kept_max:.1f} (mean {kept_mean:.2f}), at most 3 (1.0)",
        )
        report(
            all_max >= 4,
            "tiled lights: a full tile drops lights",
            f"the picture differs from the formula with all 70 lights by up to {all_max:.1f} (>= 4)",
        )
        report(
            top_max <= 3,
            "tiled lights off: 15 lights per item",
            f"with the setting off the 70 lights give the 15 strongest, differing from their formula by up to {top_max:.1f} (<= 3)",
        )
    if "overflow_tiled" in stats:
        got = stats["overflow_tiled"]["dropped"]
        report(
            got >= 6 and got % 6 == 0,
            "dropped overflow_tiled",
            f"{got} lights dropped, the weakest six of every tile that has them (a multiple of 6, at least 6)",
        )
    if "masks_off" in img and "masks_tiled" in img:
        # The sprites: A (light mask 1) top left, B (mask 2) top right, C (mask 1, z 3) bottom left, D (mask 3) bottom right. The white
        # light (mask 1) is grey, the red one (mask 2) and the blue one (items of mask 3, z up to 0) are tinted.
        for run in ("masks_off", "masks_tiled"):
            image = img[run].astype(float)
            red_a = (image[10:170, 10:310, 0] - image[10:170, 10:310, 1]).mean()
            red_b = (image[10:170, 330:630, 0] - image[10:170, 330:630, 1]).mean()
            blue_c = np.abs(image[190:350, 10:310, 2] - image[190:350, 10:310, 0]).max()
            blue_a = (image[10:170, 10:310, 2] - image[10:170, 10:310, 0]).max()
            report(
                red_a <= 0.5 and red_b >= 5,
                "tiled lights keep light masks: " + run,
                f"the red light (item mask 2) tints sprite B (R-G {red_b:.1f} >= 5) and not sprite A (R-G {red_a:.1f} <= 0.5)",
            )
            report(
                blue_c <= 2 and blue_a >= 5,
                "tiled lights keep z ranges: " + run,
                f"the blue light (z up to 0) tints sprite A (B-R up to {blue_a:.1f} >= 5) and not sprite C at z 3 (B-R up to {blue_c:.1f} <= 2)",
            )


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("render")
    ap.add_argument("--refs", required=True)
    ap.add_argument("--tol", type=int, default=1)
    ap.add_argument("--web", action="store_true")
    ap.add_argument("--mutate", default="")
    ap.add_argument("--only", default="")
    ap.add_argument("--parity", default="", help="another renderer's references the shadow runs must match (task 1013)")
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
    elif args.mutate == "beam_shape":
        # The beam cut off at the light's origin, as if it covered the wrong rect: every shape's beam loses its right-hand half.
        for shape in ("radial", "spot", "rect", "line", "polygon"):
            if "beam_shape_" + shape in img and "beam_shape_" + shape + "_off" in img:
                off = img["beam_shape_" + shape + "_off"]
                keep = img["beam_shape_" + shape].copy()
                keep[:, 300:] = off[:, 300:]
                img["beam_shape_" + shape] = keep
        expect_fail = "beam covers the shape"
    elif args.mutate == "beam_energy":
        # volumetric_use_energy that does nothing: the lights with it on draw the beams the toggle off draws.
        img["beam_en_use"] = img["beam_en_plain"]
        expect_fail = "beam follows energy"
    elif args.mutate == "beam_energy_leak":
        # A beam that follows the energy whatever the toggle says.
        img["beam_en_plain"] = img["beam_en_use"]
        expect_fail = "beam ignores energy"
    elif args.mutate == "beam_off":
        img["beam_noenv"] = img["beam_wall"]
        expect_fail = "beams cost nothing"
    elif args.mutate in (
        "contact_width",
        "contact_fixed",
        "contact_leak",
        "contact_post",
        "contact_noise",
        "contact_steps",
        "contact_seam",
    ):
        expect_fail = {
            "contact_noise": "contact penumbra is smooth",
            "contact_steps": "contact penumbra is continuous",
            "contact_seam": "contact seam: continuous",
            "contact_width": "contact penumbra width contact_r8",
            "contact_fixed": "contact penumbra width contact_r8",
            "contact_leak": "contact leaks contact_r8",
            "contact_post": "contact post: no light",
        }[args.mutate]
    elif args.mutate == "contact_directional" and "contact_directional" in img:
        img["contact_directional"] = np.clip(img["contact_directional"] + 4, 0, 255)
        expect_fail = "contact filter on a directional light"
    elif args.mutate.startswith("emission_") and args.mutate in (
        "emission_energy",
        "emission_texel",
        "emission_shader",
        "emission_tex",
        "emission_alpha",
        "emission_leak",
        "emission_lit",
    ):
        expect_fail = {
            "emission_energy": "emission dark: map energy 0.5",
            "emission_texel": "emission dark: map right half",
            "emission_shader": "emission dark: shader EMISSION",
            "emission_tex": "emission dark: EMISSION_TEXTURE",
            "emission_alpha": "emission dark: alpha 0.5",
            "emission_leak": "emission dark: leaks nowhere",
            "emission_lit": "emission lit: map left half",
        }[args.mutate]
    elif args.mutate == "tiled_off":
        # Tiled lights that do nothing: the setting on draws what it draws off.
        img["dense_tiled"] = img["dense_off"]
        img["overflow_tiled"] = img["overflow_off"]
        stats["dense_tiled"] = dict(stats["dense_off"])
        expect_fail = "tiled lights: 40 lights match the formula"
    elif args.mutate == "tiled_drop":
        # A full tile that drops the strongest lights instead of the weakest: the overflow run shows the dimmer picture.
        dimmer = np.round(dense_expected([(320.0, 180.0, 0.01, 3.0)] * 64)).astype(np.int16)
        img["overflow_tiled"] = np.repeat(dimmer[:, :, None], 3, axis=2)
        expect_fail = "tiled lights: a full tile keeps the strongest 64"
    elif args.mutate == "tiled_nodrop":
        everything = np.round(dense_expected(OVERFLOW_ALL)).astype(np.int16)
        img["overflow_tiled"] = np.repeat(everything[:, :, None], 3, axis=2)
        expect_fail = "tiled lights: a full tile drops lights"
    elif args.mutate == "tiled_cap":
        # The per-item limit leaking into the tiled path: the tiled picture is the dropping one.
        img["dense_off"] = img["dense_tiled"]
        expect_fail = "tiled lights off: the dense scene still drops lights"
    elif args.mutate == "tiled_scene":
        img["tiled_lights12"] = np.clip(img["tiled_lights12"].astype(int) + 2, 0, 255).astype(np.int16)
        expect_fail = "reference tiled_lights12"
    elif args.mutate == "tiled_mask":
        # The tile lists ignoring the light masks: sprite A gets the red light too.
        for run in ("masks_tiled", "masks_off"):
            broken = img[run].copy()
            broken[10:170, 10:310, 0] += 12
            img[run] = broken
        expect_fail = "tiled lights keep light masks"
    elif args.mutate == "tiled_z":
        for run in ("masks_tiled", "masks_off"):
            broken = img[run].copy()
            broken[190:350, 10:310, 2] += 12
            img[run] = broken
        expect_fail = "tiled lights keep z ranges"
    elif args.mutate == "tiled_stats":
        stats["dense_off"]["dropped"] = 0
        expect_fail = "dropped dense_off"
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
            # Strictly below 0.5: one level off on half of the pixels, which a 10 bit target read back by cutting the low bits
            # off gave (task 1028), is exactly 0.5.
            ok = d.mean() < 0.5 and d.max() <= 8
            report(ok, label, f"mean {d.mean():.3f} max {d.max()} (web: mean < 0.5, max <= 8)")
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

    if have("ao_hud", "ao_on"):
        # The panel (a CanvasLayer with no occluder of its own) covers the square's right edge and its halo; its picture is its flat colour
        # (0.6 x 255 = 153) whatever the world's occluders do, and the world around it is the occluded picture.
        panel = img["ao_hud"][100:260, 260:460].astype(int)
        spread = int(panel.max() - panel.min())
        world = diff(img["ao_hud"][:90], img["ao_on"][:90]).max()
        report(
            spread <= 1 and abs(float(panel.mean()) - 153.0) <= 1.5 and world <= 1,
            "ambient occlusion stays on the canvas of its occluders",
            f"a HUD panel over the square varies by {spread} (<= 1) around mean {panel.mean():.1f} (153); the world above it is {world} off the occluded one (<= 1)",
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

    # A beam that follows its light's energy (board task 571). Two lights, at x = 160 (energy 0.5) and x = 480 (energy 1.5), the beams
    # at volumetric_intensity 0.2 over the floor: a beam's brightness at a point is the picture with the beam less the one without,
    # 255 * 0.2 * (1 - d) ^ 1.5 (d: the distance from the light's middle over its half size, 160 px) times the energy when the toggle is on.
    def energy_value(run, x, centre, energy):
        d = abs(x + 0.5 - centre) / 160.0
        want = 255.0 * 0.2 * energy * max(1.0 - d, 0.0) ** 1.5
        return beam_value(run, "beam_en_base", x), want

    def energy_worst(run, scale_by_energy):
        worst, where = 0.0, ""
        for centre, energy in ((160, 0.5), (480, 1.5)):
            for dx in (-140, -100, -60, -20, 20, 60, 100, 140):
                x = centre + dx
                got, want = energy_value(run, x, centre, energy if scale_by_energy else 1.0)
                if abs(got - want) > worst:
                    worst, where = abs(got - want), f"x={x}: {got:.1f} want {want:.1f}"
        return worst, where

    if have("beam_en_plain", "beam_en_base"):
        worst, where = energy_worst("beam_en_plain", False)
        report(
            worst <= 3,
            "beam ignores energy",
            f"with volumetric_use_energy off the beams of the lights at energy 0.5 and 1.5 are the same, the falloff times 0.2: worst error {worst:.1f} (<= 3) at {where}",
        )
    if have("beam_en_use", "beam_en_base"):
        worst, where = energy_worst("beam_en_use", True)
        left = beam_value("beam_en_use", "beam_en_base", 160 - 60)
        right = beam_value("beam_en_use", "beam_en_base", 480 - 60)
        report(
            worst <= 3 and left > 5 and abs(right / left - 3.0) <= 0.3,
            "beam follows energy",
            f"with it on the beam is the falloff times 0.2 times the energy: worst error {worst:.1f} (<= 3) at {where}; "
            f"the energy 1.5 beam is {right / left if left else 0:.2f} times the energy 0.5 one at the same place (want 3 +- 0.3)",
        )

    # A beam on a shaped PointLight2D covers the shape (board task 562). The light's own contribution (the picture with the light, no
    # beam, less the picture with no light) marks where the shape lights the floor; the beam (with it, less without) must be there
    # too, with the same falloff, and nowhere else.
    if have("beam_shape_none"):
        none = img["beam_shape_none"].astype(float).mean(axis=2)
        for shape in ("radial", "spot", "rect", "line", "polygon"):
            if not have("beam_shape_" + shape, "beam_shape_" + shape + "_off"):
                continue
            off = img["beam_shape_" + shape + "_off"].astype(float).mean(axis=2)
            light = off - none
            beam = img["beam_shape_" + shape].astype(float).mean(axis=2) - off
            core = light > 20
            lit = light > 1.5
            if core.sum() < 1500:
                report(
                    False,
                    "beam covers the shape: " + shape,
                    f"the light itself lights only {int(core.sum())} pixels past 20",
                )
                continue
            covered = float((beam[core] > 3).mean())
            outside = int(((beam > 6) & (light <= 0.5)).sum())
            either = lit | (beam > 3)
            corr = float(np.corrcoef(light[either], beam[either])[0, 1]) if beam[either].std() > 0 else 0.0
            report(
                covered >= 0.97 and outside <= 0.02 * int(lit.sum()) and corr >= 0.97,
                "beam covers the shape: " + shape,
                f"the beam is there on {covered * 100:.1f}% of the {int(core.sum())} pixels the light lights past 20 (>= 97%), "
                f"on {outside} where it lights nothing (<= {int(0.02 * lit.sum())}), correlation with the light {corr:.3f} (>= 0.97)",
            )

    tiled_checks(img, stats, args.mutate)
    emission_checks(img, args.mutate)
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

    # --- parity: the shadow runs must be the other renderer's picture. The stored references alone would follow this renderer
    # wherever it went when they were last recorded.
    if args.parity:
        for n in sorted(img):
            path = os.path.join(args.parity, n + ".png")
            if not n.startswith(("contact_", "shadows", "beam_wall")) or not os.path.exists(path):
                continue
            image = img[n]
            if n == "contact_scene" and args.mutate == "parity":  # one texel off, as a different filter would be
                image = np.roll(image, 1, axis=1)
            d = diff(image, load(args.parity, n))
            report(
                d.max() <= 3, "parity " + n, f"differs from {os.path.basename(args.parity)} by up to {d.max()} (<= 3)"
            )
    if args.mutate == "parity":
        expect_fail = "parity contact_scene"

    # --- bias: a picture that reads one level low (or high) on a large part of its pixels passes every per pixel bound of 1,
    # so the lit runs' mean signed difference from the other renderer is bounded too. A 10 bit viewport read back by cutting
    # the low bits off (task 1028) was -0.25 to -0.48 here; rounded it is within 0.05 of nothing.
    if args.parity:
        for n in BIAS_RUNS:
            path = os.path.join(args.parity, n + ".png")
            if n not in img or not os.path.exists(path):
                continue
            image = img[n]
            if n == "lights12" and args.mutate == "bias":  # one level low on every other pixel
                image = image.copy().astype(int)
                image[::2] -= 1
                image = np.clip(image, 0, 255)
            bias = float((image.astype(int) - load(args.parity, n).astype(int)).mean())
            report(
                abs(bias) <= BIAS,
                "bias " + n,
                f"mean signed difference from {n}.png of --parity {bias:+.3f} (within {BIAS})",
            )
    if args.mutate == "bias":
        expect_fail = "bias lights12"

    # --- stats
    for n, s in sorted(stats.items()):
        want = DROPPED.get(n, 0)
        if n == "overflow_tiled":
            continue  # checked in tiled_checks(): a multiple of 6
        want = DROPPED_TILED.get(n, want)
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
