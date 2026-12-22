#!/usr/bin/env python3
"""Checks one run of the 2D GI pass fixture (project/main.gd) against what the passes must produce (board task 545).

    check.py <result.json> [--web] [--mutate KIND] [--renderer forward_plus|mobile|compatibility]

result.json holds, per run, what main.gd read back from the engine: cascade 0's mean radiance at probes, a few texels of the
capture, the passes' info and a hash of the picture. The checks (not stored pictures: the formulas the passes must follow):

* capture: each gi_mode puts what it must into the capture (an emitter its emission with opacity 0, an occluder its color
  times the bounce with opacity 1, both the sum, none nothing, empty space nothing).
* falloff: one emitter in an empty scene gives, at every distance and direction, the mean radiance the geometry says (a disc of
  radius R at distance r covers asin(R / r) / pi of the directions, so L * asin(R / r) / pi, which falls off as 1 / r), the
  ratio between the channels is the emission's, half the emission gives half the light, and the same at quarter resolution.
* layout: the textures are the size the settings say, and the passes are the number the settings say.
* leak: a thin wall (1 GI pixel) between an emitter and the probes behind it lets next to nothing through, against the same
  scene without the wall, and does not change the probes in front of it. With the bilinear fix on as well.
* fix: the bilinear fix does something (the info says so and the picture of cascade 0 changes).
* off: with GI off nothing runs (no info), the picture is the same as the one of the scene with nothing marked, and so is it
  with GI on (nothing reads the GI picture before phase 9); with GI on and nothing marked there is no picture.

--mutate KIND breaks one input on purpose, with a run of the real engine that must fail the check or a wrong expectation, and
exits 0 only if the check that guards it fails: it proves the check can. KIND is one of falloff, energy, quarter, leak, gap,
fix_same, fix_info, surface, capture_mode, capture_bounce, passes, layout, off_info, off_pixels, off_on, empty.

Compatibility has no GI: --renderer compatibility only checks that nothing ran and the pictures are the same.
"""

import argparse
import json
import math
import sys

EMIT = (6.0, 4.0, 2.0)
MODES_EMIT = (2.0, 1.0, 0.5)
RADIUS = 8.0  # the emitter's radius, in screen pixels
BOUNCE = 0.1


def srgb_to_linear(c):
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


class Report:
    def __init__(self):
        self.failed = []
        self.lines = []

    def check(self, name, ok, detail=""):
        self.lines.append(("PASS" if ok else "FAIL", name, detail))
        if not ok:
            self.failed.append(name)

    def print(self):
        for status, name, detail in self.lines:
            print(f"{status} {name}{': ' + detail if detail else ''}")


def mean(xs):
    return sum(xs) / len(xs) if xs else 0.0


def medium_mean(dist):
    """Mean radiance over all directions at a distance from a glowing disc that does not block (an EMITTER item), in units of its
    emission per pixel of path: (1 / 2 pi) times the integral over the directions of the chord through the disc."""
    if dist <= RADIUS:
        return float("nan")
    theta0 = math.asin(RADIUS / dist)
    n = 400
    total = 0.0
    for i in range(n):
        th = -theta0 + (i + 0.5) / n * 2.0 * theta0
        total += 2.0 * math.sqrt(max(RADIUS * RADIUS - (dist * math.sin(th)) ** 2, 0.0)) * (2.0 * theta0 / n)
    return total / (2.0 * math.pi)


def surface_mean(dist):
    """The same for a disc that blocks (a surface of that radiance): the share of the directions it covers."""
    return math.asin(min(RADIUS / dist, 1.0)) / math.pi


def ring_stats(run, center, model, exponent=1.0, scale=1.0):
    """Per ring radius: the measured mean over its probes (per channel) and the formula's, for the emitter at center."""
    rings = {}
    for x, y, r, g, b in run["samples"]:
        d = math.hypot(x - center[0], y - center[1])
        key = round(d / 8.0)  # the probes of one ring are within a probe (2 GI pixels) of each other
        rings.setdefault(key, []).append((d, (r, g, b)))
    out = []
    for key in sorted(rings):
        pts = rings[key]
        d = mean([p[0] for p in pts])
        measured = [mean([p[1][c] for p in pts]) for c in range(3)]
        expected = [0.0, 0.0, 0.0]
        for dd, _ in pts:
            f = medium_mean(dd) if model == "medium" else surface_mean(dd)
            if exponent != 1.0:
                f = (RADIUS / dd) ** exponent * (RADIUS if model == "medium" else 1.0 / math.pi)
            for c in range(3):
                expected[c] += EMIT[c] * scale * f / len(pts)
        out.append((d, measured, expected))
    return out


def check_falloff(rep, name, run, center, tol, model="medium", exponent=1.0, scale=1.0):
    if not run.get("samples"):
        rep.check(name, False, "no samples read back")
        return
    stats = ring_stats(run, center, model, exponent, scale)
    worst = 0.0
    worst_at = None
    for d, m, e in stats:
        for c in range(3):
            err = abs(m[c] - e[c]) / max(e[c], 1e-9)
            if err > worst:
                worst, worst_at = err, (d, c)
    ratios = [m[c] / max(e[c], 1e-9) for _, m, e in stats for c in range(3)]
    bias = mean(ratios)
    rep.check(
        name + " bias",
        0.90 <= bias <= 1.25,
        f"the light is {bias:.2f} times the formula's on average (between 0.90 and 1.25: the capture's edge is soft, so a disc is seen a little larger)",
    )
    ok = worst <= tol
    rep.check(
        name,
        ok,
        f"largest ring error {worst * 100:.1f} % (limit {tol * 100:.0f} %)"
        + (f" at {worst_at[0]:.0f} px channel {worst_at[1]}" if worst_at else ""),
    )
    # The slope of the falloff in log-log, against the formula's own.
    xs = [math.log(d) for d, _, _ in stats]
    ys = [math.log(max(m[0], 1e-12)) for _, m, _ in stats]
    es = [math.log(max(e[0], 1e-12)) for _, _, e in stats]

    def slope(a, b):
        n = len(a)
        ma, mb = mean(a), mean(b)
        return sum((a[i] - ma) * (b[i] - mb) for i in range(n)) / max(sum((a[i] - ma) ** 2 for i in range(n)), 1e-12)

    sm, se = slope(xs, ys), slope(xs, es)
    rep.check(name + " slope", abs(sm - se) <= 0.12, f"log-log slope {sm:.2f} against the formula's {se:.2f}")
    # Channel ratio: the emission's 6 : 4 : 2.
    r_ok = all(
        abs(m[1] / max(m[0], 1e-9) - EMIT[1] / EMIT[0]) < 0.03
        and abs(m[2] / max(m[0], 1e-9) - EMIT[2] / EMIT[0]) < 0.03
        for _, m, _ in stats
    )
    rep.check(name + " colour", r_ok, "g/r and b/r of every ring are the emission's")


def total(run, which):
    return [s[2] + s[3] + s[4] for s in run["samples"] if which(s)]


def leak_numbers(wall, open_run):
    """Behind the wall (x > 230) and in front of it (x < 195): the walled scene's light over the open scene's."""

    def behind(s):
        return s[0] > 230

    def front(s):
        return s[0] < 195

    out = {}
    for key, f in (("behind", behind), ("front", front)):
        a = sum(total(wall, f))
        b = sum(total(open_run, f))
        out[key] = a / b if b > 0 else float("nan")
    return out


def check_leak(rep, name, wall, open_run, behind_max, front_range):
    if not wall.get("samples") or not open_run.get("samples"):
        rep.check(name, False, "no samples read back")
        return
    n = leak_numbers(wall, open_run)
    rep.check(
        name + " behind",
        n["behind"] <= behind_max,
        f"{n['behind'] * 100:.1f} % of the open scene's light gets through (limit {behind_max * 100:.0f} %)",
    )
    lo, hi = front_range
    rep.check(
        name + " front",
        lo <= n["front"] <= hi,
        f"in front the light is {n['front'] * 100:.1f} % of the open scene's (between {lo * 100:.0f} and {hi * 100:.0f} %)",
    )


def run_checks(res, mutate, renderer):
    rep = Report()
    env = res["_env"]
    view = env["view"]
    center = (view[0] / 2.0, view[1] / 2.0)
    R = dict(res)

    if renderer == "compatibility":
        # No GI on the Compatibility renderer: nothing runs, the picture does not change.
        for name in ("single", "wall", "modes", "empty", "off_unmarked", "off_marked", "on_marked"):
            if name in R:
                rep.check(f"{name} no info", R[name]["info"] == {}, "the renderer has no GI passes")
        hashes = {R[n]["hash"] for n in ("off_unmarked", "off_marked", "on_marked") if n in R}
        rep.check("off identical", len(hashes) == 1, f"{len(hashes)} different pictures")
        return rep

    # Mutations: swap the run a check reads for one that must fail it.
    if mutate == "energy":
        R["single"] = R["single_dim"]
    if mutate == "quarter":
        R["single_quarter"] = R["single"]
    if mutate == "gap":
        R["wall"] = R["wall_gap"]
        R["wall_fix"] = R["wall_gap"]
    if mutate == "leak":
        R["wall"] = R["wall_open"]
        R["wall_fix"] = R["wall_open_fix"]
    if mutate == "fix_same":
        R["wall_fix"] = dict(R["wall"], info=R["wall_fix"]["info"])
    if mutate == "fix_info":
        R["wall_fix"] = dict(R["wall_fix"], info=R["wall"]["info"])
    if mutate == "off_info":
        R["off_marked"] = dict(R["off_marked"], info=R["on_marked"]["info"])
    if mutate == "off_pixels":
        R["off_marked"] = dict(R["off_marked"], hash=R["off_changed"]["hash"])
    if mutate == "off_on":
        R["on_marked"] = dict(R["on_marked"], hash=R["on_marked"]["hash"] ^ 1)
    if mutate == "empty":
        R["empty"] = R["on_marked"]

    # capture
    modes = R["modes"]
    lin = [srgb_to_linear(c) for c in (0.5, 0.25, 1.0)]
    bounce = BOUNCE * (2.0 if mutate == "capture_bounce" else 1.0)
    occ = [c * bounce for c in lin]
    expect = [
        (
            "emitter",
            [MODES_EMIT[0] * 2, MODES_EMIT[1] * 2, MODES_EMIT[2] * 2, 0.0],
        ),  # per viewport pixel of path: two of them per GI pixel
        ("occluder", [occ[0], occ[1], occ[2], 1.0]),
        ("both", [MODES_EMIT[0] + occ[0], MODES_EMIT[1] + occ[1], MODES_EMIT[2] + occ[2], 1.0]),
        ("none", [0.0, 0.0, 0.0, 0.0]),
        ("empty space", [0.0, 0.0, 0.0, 0.0]),
    ]
    if mutate == "capture_mode":
        expect[0], expect[1] = expect[1], expect[0]
    if len(modes.get("texels", [])) != 5:
        rep.check("capture", False, "the capture was not read back")
    else:
        for (name, want), t in zip(expect, modes["texels"]):
            got = t[2:6]
            err = max(abs(got[i] - want[i]) for i in range(4))
            tol = 0.02 * max(want) + 0.004
            rep.check(
                f"capture {name}",
                err <= tol,
                f"got ({', '.join(f'{v:.4f}' for v in got)}) want ({', '.join(f'{v:.4f}' for v in want)})",
            )

    # falloff
    exponent = 2.0 if mutate == "falloff" else 1.0
    if mutate == "surface":
        R["single_surface"] = R["single"]
    check_falloff(rep, "falloff", R["single"], center, 0.30, "medium", exponent)
    check_falloff(rep, "falloff surface", R["single_surface"], center, 0.30, "surface", exponent)
    d = R["single_dim"]
    s = R["single"]
    if d.get("samples") and s.get("samples"):
        ratios = [
            d["samples"][i][2] / max(s["samples"][i][2], 1e-9)
            for i in range(min(len(d["samples"]), len(s["samples"])))
            if s["samples"][i][2] > 1e-3
        ]
        rep.check(
            "energy",
            abs(mean(ratios) - 0.5) < 0.02,
            f"half the emission gives {mean(ratios):.3f} of the light (want 0.5)",
        )
    check_falloff(rep, "falloff quarter", R["single_quarter"], center, 0.30, "medium")

    # layout and pass count
    for name, divisor, cascades in (("single", 2, 5), ("single_quarter", 4, 4), ("wall_fix", 2, 5)):
        info = R[name]["info"]
        if not info:
            rep.check(f"layout {name}", False, "no info")
            continue
        content = (math.ceil(view[0] / divisor), math.ceil(view[1] / divisor))
        unit = 1 << cascades
        size = (math.ceil(content[0] / unit) * unit, math.ceil(content[1] / unit) * unit)
        if mutate == "layout":
            size = (size[0] + unit, size[1])
        ok = (
            info["content"] == list(content)
            and info["size"] == list(size)
            and info["cascades"] == cascades
            and info["resolution_divisor"] == divisor
        )
        rep.check(
            f"layout {name}",
            ok,
            f"content {info['content']} size {info['size']} cascades {info['cascades']} (want {list(content)} {list(size)} {cascades})",
        )
        jumps = 0
        j = 1
        while j * 2 < max(content):
            j *= 2
        while j >= 1:
            jumps += 1
            j //= 2
        want_passes = 1 + jumps + cascades + (1 if mutate == "passes" else 0)
        rep.check(
            f"passes {name}",
            info["passes"] == want_passes,
            f"{info['passes']} compute passes (the seed, {jumps} jumps, {cascades} cascades = {want_passes})",
        )

    # leak
    check_leak(rep, "leak", R["wall"], R["wall_open"], 0.20, (0.80, 1.20))
    check_leak(rep, "leak fix", R["wall_fix"], R["wall_open_fix"], 0.12, (0.80, 1.20))
    if R["wall"].get("samples") and R["wall_fix"].get("samples"):
        n0 = leak_numbers(R["wall"], R["wall_open"])["behind"]
        n1 = leak_numbers(R["wall_fix"], R["wall_open_fix"])["behind"]
        rep.check(
            "fix leaks less",
            n1 < n0 * 0.85,
            f"the bilinear fix lets {n1 * 100:.1f} % through, without it {n0 * 100:.1f} %",
        )

    # the bilinear fix
    a, b = R["wall"], R["wall_fix"]
    rep.check(
        "fix info",
        b["info"].get("bilinear_fix") is True and a["info"].get("bilinear_fix") is False,
        f"bilinear_fix {a['info'].get('bilinear_fix')} without, {b['info'].get('bilinear_fix')} with",
    )
    if a.get("samples") and b.get("samples") and len(a["samples"]) == len(b["samples"]):
        diff = max(abs(a["samples"][i][2] - b["samples"][i][2]) for i in range(len(a["samples"])))
        rep.check("fix changes the picture", diff > 1e-4, f"largest difference of a probe's mean radiance {diff:.5f}")
    else:
        rep.check("fix changes the picture", False, "no samples")

    # off
    off_u, off_m, on_m, empty = R["off_unmarked"], R["off_marked"], R["on_marked"], R["empty"]
    rep.check(
        "off runs nothing",
        off_u["info"] == {} and off_m["info"] == {},
        f"info of the GI-off runs: {off_u['info']} {off_m['info']}",
    )
    rep.check(
        "off identical",
        off_u["hash"] == off_m["hash"],
        "the picture with gi modes set and GI off is the picture without them",
    )
    rep.check(
        "on runs",
        on_m["info"].get("ran") is True
        and on_m["info"].get("texture_valid") is True
        and on_m["info"].get("passes", 0) > 0,
        f"info with GI on: ran {on_m['info'].get('ran')} passes {on_m['info'].get('passes')}",
    )
    rep.check(
        "on identical", on_m["hash"] == off_u["hash"], "nothing reads the GI picture yet, so GI on changes no pixel"
    )
    rep.check(
        "empty",
        empty["info"].get("ran") is False and empty["info"].get("texture_valid") is False,
        f"GI on, nothing marked: ran {empty['info'].get('ran')}, texture valid {empty['info'].get('texture_valid')}",
    )
    return rep


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("result")
    ap.add_argument("--mutate")
    ap.add_argument("--renderer", default="forward_plus")
    ap.add_argument("--web", action="store_true")
    args = ap.parse_args()
    res = json.load(open(args.result))
    if args.mutate:
        rep = run_checks(res, args.mutate, args.renderer)
        if rep.failed:
            print(f"OK mutate {args.mutate}: fails {', '.join(rep.failed)}")
            return 0
        rep.print()
        print(f"FAIL mutate {args.mutate}: no check failed")
        return 1
    rep = run_checks(res, None, args.renderer)
    rep.print()
    print(
        f"{len(rep.lines) - len(rep.failed)} of {len(rep.lines)} checks passed"
        + (f", failed: {', '.join(rep.failed)}" if rep.failed else "")
    )
    return 1 if rep.failed else 0


if __name__ == "__main__":
    sys.exit(main())
