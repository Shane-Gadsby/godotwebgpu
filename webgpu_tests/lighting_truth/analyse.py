#!/usr/bin/env python3
"""Brightness against the path traced truth, by region (webgpu_tests/lighting_truth).

analyse.py <capture dir> [--expected expected.json] [--sheets DIR] [--write-table FILE]

The captures are <variant>_<camera>.f32 (raw RGB float32, top row first) at project/scene.json's resolution; they are box
filtered to the truth's (the web run's arrive filtered). A ray caster over the same scene splits each picture into regions: the sunlit floor, the shade
of the sunlit room, the windowless room and the three head-sized spheres. Each row is the region's mean luminance over the
truth's, and the mean absolute error inside it over the truth's mean. With --expected, a row outside its range, or a row
the file names that the captures lack, fails the run (a variant printed as SKIP by the capture is left out).
"""

import argparse
import glob
import json
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
SCENE = json.load(open(os.path.join(HERE, "project", "scene.json")))
FULL_W, FULL_H = SCENE["res"]
W, H = FULL_W // 2, FULL_H // 2
REGIONS = ["sunlit", "roomA_shade", "roomB", "roomB_junction", "roomB_seam", "head_red", "head_mid", "head_b"]
# How near a second surface makes a point one where two surfaces meet (metres).
JUNCTION = 0.12
# The edges themselves: a line a few pixels wide along them, which the wider region averages away (metres).
SEAM = 0.04
# Pixels the scroll test lets differ by over 16 levels.
STARTED_MOST = 0.001


def norm(v):
    return v / np.linalg.norm(v, axis=-1, keepdims=True)


def rays(cam):
    eye = np.array(cam["eye"], float)
    f = norm(np.array(cam["at"], float) - eye)
    r = norm(np.cross(f, [0, 1, 0]))
    u = np.cross(r, f)
    t = np.tan(np.radians(SCENE["vfov"]) / 2)
    xs = ((np.arange(W) + 0.5) / W * 2 - 1) * t * W / H
    ys = (1 - (np.arange(H) + 0.5) / H * 2) * t
    return eye, norm(f[None, None, :] + xs[None, :, None] * r[None, None, :] + ys[:, None, None] * u[None, None, :])


def trace(o, d):
    """Nearest hit of rays o, d (..., 3): t, object id (boxes first, then spheres, -1 none), normal."""
    shape = d.shape[:-1]
    best = np.full(shape, 1e9)
    ids = np.full(shape, -1)
    normals = np.zeros(shape + (3,))
    o = np.broadcast_to(o, d.shape)
    for i, b in enumerate(SCENE["boxes"]):
        half = np.array(b["size"]) / 2
        a = np.radians(b["rot_y"])
        rot = np.array([[np.cos(a), 0, -np.sin(a)], [0, 1, 0], [np.sin(a), 0, np.cos(a)]])
        lo = (o - np.array(b["center"])) @ rot.T
        ld = d @ rot.T
        with np.errstate(divide="ignore", invalid="ignore"):
            inv = 1.0 / ld
            t0 = (-half - lo) * inv
            t1 = (half - lo) * inv
        near = np.minimum(t0, t1)
        axis = np.argmax(near, -1)
        near = np.max(near, -1)
        hit = (near < np.min(np.maximum(t0, t1), -1)) & (near > 1e-5) & (near < best)
        n = np.zeros(shape + (3,))
        np.put_along_axis(n, axis[..., None], -np.sign(np.take_along_axis(ld, axis[..., None], -1)), -1)
        best = np.where(hit, near, best)
        ids = np.where(hit, i, ids)
        normals = np.where(hit[..., None], n @ rot, normals)
    for j, s in enumerate(SCENE["spheres"]):
        c = np.array(s["center"])
        oc = o - c
        bq = (oc * d).sum(-1)
        disc = bq * bq - ((oc * oc).sum(-1) - s["radius"] ** 2)
        t = -bq - np.sqrt(np.maximum(disc, 0))
        hit = (disc > 0) & (t > 1e-5) & (t < best)
        best = np.where(hit, t, best)
        ids = np.where(hit, len(SCENE["boxes"]) + j, ids)
        normals = np.where(hit[..., None], norm(o + d * t[..., None] - c), normals)
    return best, ids, normals


def regions(cam):
    eye, d = rays(cam)
    t, ids, n = trace(eye, d)
    p = eye + d * t[..., None]
    hit = ids >= 0
    to_sun = norm(np.array(SCENE["sun"]["dir_to_light"], float))
    _, blocker, _ = trace(p + n * 1e-3, np.broadcast_to(to_sun, d.shape))
    sunlit = hit & (blocker < 0) & ((n * to_sun).sum(-1) > 0.02)
    # Drop silhouette pixels and the sun shadow's boundary: a pixel there is judging anti-aliasing, not light.
    keep = hit.copy()
    for dy in (-2, 0, 2):
        for dx in (-2, 0, 2):
            keep &= np.roll(np.roll(ids, dy, 0), dx, 1) == ids
            keep &= np.roll(np.roll(sunlit, dy, 0), dx, 1) == sunlit
    out = {
        "sunlit": keep & sunlit,
        "roomA_shade": keep & ~sunlit & (p[..., 0] > -3.1),
        "roomB": keep & ~sunlit & (p[..., 0] <= -3.1),
    }
    # Where walls, floor and ceiling meet in the windowless room: a second box within JUNCTION of the point. This is where
    # probes the surface cannot see leak in (the bright seams of board task 1128). The boxes there are axis aligned.
    near = np.zeros(ids.shape, bool)
    seam = np.zeros(ids.shape, bool)
    for i, b in enumerate(SCENE["boxes"]):
        gap = np.linalg.norm(np.maximum(np.abs(p - np.array(b["center"])) - np.array(b["size"]) / 2, 0), axis=-1)
        near |= (gap < JUNCTION) & (ids != i)
        seam |= (gap < SEAM) & (ids != i)
    out["roomB_junction"] = hit & near & ~sunlit & (p[..., 0] <= -3.1)
    out["roomB_seam"] = hit & seam & ~sunlit & (p[..., 0] <= -3.1)
    for j, s in enumerate(SCENE["spheres"]):
        if s["name"].startswith("head"):
            out[s["name"]] = keep & ~sunlit & (ids == len(SCENE["boxes"]) + j)
    return hit, out


def mirror_regions():
    """The mirror camera's picture is a_away's flipped left to right, inside the mirror."""
    away = next(c for c in SCENE["cams"] if c["name"] == "a_away")
    hit, masks = regions(away)
    x = np.abs((np.arange(W) + 0.5) / W * 2 - 1)
    y = np.abs((np.arange(H) + 0.5) / H * 2 - 1)
    t = np.tan(np.radians(SCENE["vfov"]) / 2)
    distance = np.linalg.norm(np.subtract(SCENE["mirror"]["center"], SCENE["mirror"]["eye"]))
    half = np.divide(SCENE["mirror"]["size"], 2)
    # A margin inside the mirror's edge.
    inside = (x[None, :] < 0.9 * half[0] / (distance * t * W / H)) & (y[:, None] < 0.9 * half[1] / (distance * t))
    return hit[:, ::-1] & inside, {name: mask[:, ::-1] & inside for name, mask in masks.items()}


def luminance(a):
    return a[..., 0] * 0.2126 + a[..., 1] * 0.7152 + a[..., 2] * 0.0722


def load_capture(path):
    a = np.fromfile(path, dtype=np.float32)
    if a.size == W * H * 3:  # The web run downloads at half size.
        return a.reshape(H, W, 3)
    if a.size != FULL_W * FULL_H * 3:
        sys.exit(f"{path}: {a.size} floats, not the {FULL_W}x{FULL_H} the scene asks for")
    return a.reshape(H, 2, W, 2, 3).mean((1, 3))


def load_truth(mode, camera):
    path = os.path.join(HERE, "truth", f"truth_{mode}_{camera}.npz")
    return np.load(path)["arr_0"].astype(np.float32) if os.path.exists(path) else None


def sheet(path, tiles, exposure):
    from PIL import Image, ImageDraw

    cols = 3
    image = Image.new("RGB", (W * cols, (H + 22) * ((len(tiles) + cols - 1) // cols)), (20, 20, 20))
    draw = ImageDraw.Draw(image)
    for i, (name, a) in enumerate(tiles):
        a = np.clip(a * exposure, 0, 1)
        a = np.where(a <= 0.0031308, a * 12.92, 1.055 * a ** (1 / 2.4) - 0.055)
        x, y = (i % cols) * W, (i // cols) * (H + 22)
        image.paste(Image.fromarray((a * 255 + 0.5).astype(np.uint8)), (x, y + 22))
        draw.text((x + 6, y + 4), name, fill=(255, 255, 255))
    image.save(path, quality=90)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("captures")
    parser.add_argument("--expected")
    parser.add_argument("--sheets", help="directory for side by side pictures, one a camera, at one exposure")
    parser.add_argument(
        "--started", help="captures by a camera that started in place: each must match the one that moved there"
    )
    parser.add_argument("--walked", help="captures by a camera that went there a step a frame, checked like the others")
    parser.add_argument("--skipped", default="", help="variants the capture could not render, comma separated")
    args = parser.parse_args()

    found = {}
    for path in glob.glob(os.path.join(args.captures, "*.f32")):
        for camera in SCENE["cams"] + [{"name": "mirror"}]:
            suffix = "_{}.f32".format(camera["name"])
            if path.endswith(suffix):
                found[(os.path.basename(path)[: -len(suffix)], camera["name"])] = path
    if not found:
        sys.exit("no captures in " + args.captures)

    rows = {}
    for camera in SCENE["cams"] + [{"name": "mirror"}]:
        name = camera["name"]
        variants = sorted(v for v, c in found if c == name)
        if not variants:
            continue
        if name == "mirror":
            hit, masks = mirror_regions()
            full = load_truth("full", "a_away")[:, ::-1]
            direct = None
        else:
            hit, masks = regions(camera)
            full = load_truth("full", name)
            direct = load_truth("direct", name)
        tiles = [("truth (path traced)", full)]
        for variant in variants:
            picture = load_capture(found[(variant, name)])
            tiles.append((variant, picture))
            # The "direct" variant (sun only) is the calibration row: it is compared with the direct only truth.
            truth = direct if variant == "direct" else full
            if truth is None:
                continue
            for region, mask in masks.items():
                if variant == "direct" and region != "sunlit":
                    continue
                if mask.sum() < 50:
                    continue
                t, g = luminance(truth)[mask], luminance(picture)[mask]
                rows[(variant, f"{name}/{region}")] = (
                    float(g.mean() / t.mean()),
                    float(np.abs(g - t).mean() / t.mean()),
                )
        if args.sheets:
            os.makedirs(args.sheets, exist_ok=True)
            exposure = 0.18 / max(float(np.median(luminance(full)[hit])), 1e-4) * (1.6 if name != "b_in" else 1.0)
            sheet(os.path.join(args.sheets, f"sheet_{name}.jpg"), tiles, exposure)

    expected = json.load(open(args.expected))["variants"] if args.expected else {}
    skipped = [s for s in args.skipped.split(",") if s]
    failures = 0
    print(f"{'variant':<12} {'camera/region':<22} {'x truth':>10} {'error':>8}  allowed")
    keys = sorted(rows, key=lambda k: (k[0], k[1].split("/")[0], REGIONS.index(k[1].split("/")[1])))
    for variant, row in keys:
        ratio, mae = rows[(variant, row)]
        limit = expected.get(variant, {}).get(row)
        note = ""
        if limit:
            (low, high), most = limit["ratio"], limit["error"]
            note = f"{low:.2f}..{high:.2f}, error <= {most * 100:.0f}%"
            if not (low <= ratio <= high and mae <= most):
                note += "  FAIL"
                failures += 1
        print(f"{variant:<12} {row:<22} {ratio:>10.2f} {mae * 100:>7.0f}%  {note}")
    started = sorted(glob.glob(os.path.join(args.started, "*.f32"))) if args.started else []
    for path in started:
        name = os.path.basename(path)
        for how, directory in (("jumped", args.captures), ("walked", args.walked)):
            moved = os.path.join(directory or "", name)
            if not directory or not os.path.exists(moved):
                continue
            # As the dark room is looked at: 8 times exposure, in display levels.
            a, b = (np.clip(luminance(load_capture(p)) * 8, 0, 1) ** (1 / 2.2) * 255 for p in (moved, path))
            differs = float((np.abs(a - b) > 16).mean())
            note = f"{how} there and started there differ in at most {STARTED_MOST * 100:.1f}% of pixels"
            if differs > STARTED_MOST:
                note += "  FAIL"
                failures += 1
            print(f"{name[:-4] + ', ' + how:<35} {differs * 100:>7.2f}%  {note}")
    for variant, limits in expected.items():
        if variant in skipped:
            print(f"SKIP {variant}: not rendered on this machine")
            continue
        if not any(v == variant for v, _ in rows):
            continue  # Not asked for in this run.
        for row in limits:
            if (variant, row) not in rows:
                print(f"FAIL {variant} {row}: named in the expected file but not captured")
                failures += 1
    if args.expected:
        print("LIGHTING_TRUTH OK" if failures == 0 else f"LIGHTING_TRUTH FAIL: {failures} rows out of range")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
