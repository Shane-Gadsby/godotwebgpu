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
* off: with GI off nothing runs (no info) and the picture is the same as the one of the scene with nothing marked, bit for bit;
  with GI on and nothing marked there is no picture.
* consume (phase 9, the "consume_*" runs): small gray receiver boxes take the indirect light in canvas.glsl, and the lit pixel is
  held to (a) the shader's own formula, the box's color times the mean of the four bins the fixture fetches from cascade 0
  (weighed by the normal when the box has a normal map), (b) the physics, the single emitter's mean radiance at that distance,
  (c) the bounce strength (half gives half, zero gives none), (d) the environment's item mask, (e) a wall between emitter and
  receivers, (f) the draw order of an emitting and an occluding box (z), (g) a normal map facing the emitter or away from it,
  and (h) GI off giving the picture of the scene with nothing marked.

--mutate KIND breaks one input on purpose, with a run of the real engine that must fail the check or a wrong expectation, and
exits 0 only if the check that guards it fails: it proves the check can. KIND is one of falloff, energy, quarter, leak, gap,
fix_same, fix_info, surface, capture_mode, capture_bounce, passes, layout, off_info, off_pixels, off_on, empty, and for the
consumption c_formula, c_physics, c_strength, c_zero, c_off, c_offhash, c_mask1, c_mask3, c_wall, c_tiles, c_z, c_normal, c_normal_left, c_leak,
and for the lights and occluders (board task 592) l_none, l_energy, l_size, l_sub, l_off, l_shadow, o_wall, o_line, o_alpha0,
o_mask0, o_light, o_texel, o_draws, o_uploads, o_stale.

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
        if "light_gi_off" in R:
            rep.check(
                "light nothing",
                R["light_gi"]["info"] == {} and R["light_gi"]["hash"] == R["light_plain"]["hash"],
                "Compatibility draws a light with gi_contribute as one without",
            )
        hashes = {R[n]["hash"] for n in ("off_unmarked", "off_marked", "on_marked") if n in R}
        rep.check("off identical", len(hashes) == 1, f"{len(hashes)} different pictures")
        if "consume_single" in R and "consume_plain" in R:
            rep.check(
                "consume nothing",
                R["consume_single"]["hash"] == R["consume_plain"]["hash"],
                "Compatibility draws the consume scene as the one with nothing marked",
            )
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
        R["on_marked"] = dict(R["on_marked"], hash=R["off_unmarked"]["hash"])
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
        "on changes the picture",
        on_m["hash"] != off_u["hash"],
        "with GI on the items lit by the emitter and the walls differ from the scene with GI off",
    )
    rep.check(
        "empty",
        empty["info"].get("ran") is False and empty["info"].get("texture_valid") is False,
        f"GI on, nothing marked: ran {empty['info'].get('ran')}, texture valid {empty['info'].get('texture_valid')}",
    )
    check_consume(rep, R, mutate, center)
    check_lights(rep, R, mutate)
    check_occluders(rep, R, mutate)
    if not env.get("web"):
        # The web reports no texture memory of its own (the figure does not follow the textures), so this is a native check.
        check_leak_runs(rep, R, mutate)
    return rep


# ------------------------------------------------------------------- lights and occluders (board task 592)


def probe_sum(run):
    return sum(s[2] + s[3] + s[4] for s in run.get("samples", []))


def check_lights(rep, R, mutate):
    R = dict(R)
    if mutate == "l_none":
        R["light_gi"] = R["light_plain"]
    if mutate == "l_energy":
        R["light_gi_half"] = R["light_gi"]
    if mutate == "l_size":
        R["light_gi_big"] = R["light_gi_half"]
    if mutate == "l_sub":
        R["light_sub"] = R["light_gi"]
    if mutate == "l_shadow":
        R["light_shadow"] = R["light_noshadow"]
    if mutate == "l_off":
        R["light_gi_off"] = dict(R["light_gi_off"], hash=R["light_gi"].get("hash"))

    g = R["light_gi"]
    ok = g["info"].get("ran") is True and probe_sum(g) > 0.01
    detail = f"ran {g['info'].get('ran')}, probes outside the light see {probe_sum(g):.4f}"
    rep.check("light bounces", ok, detail)
    # The absolute figure, at the brightness the user chose (board task 592): four times it was the first build's.
    rep.check(
        "light brightness",
        0.19 <= probe_sum(g) <= 0.27,
        f"probes outside the light see {probe_sum(g):.4f} (want 0.226, 0.19 to 0.27)",
    )
    plain = R["light_plain"]
    rep.check(
        "light without gi_contribute",
        plain["info"].get("ran") is False,
        f"nothing to trace: ran {plain['info'].get('ran')}",
    )
    if ok:
        ratio = [sum(s[2 + c] for s in g["samples"]) for c in range(3)]
        rep.check(
            "light colour", ratio[0] > ratio[1] > ratio[2] > 0.0, f"rgb of the probes {[round(v, 4) for v in ratio]}"
        )
        half = probe_sum(R["light_gi_half"]) / probe_sum(g)
        rep.check("light energy", abs(half - 0.5) < 0.03, f"half the energy gives {half:.3f} of the light (want 0.5)")
        big = probe_sum(R["light_gi_big"]) / probe_sum(g)
        rep.check(
            "light size",
            0.75 <= big <= 1.3,
            f"a light twice as large, seen from twice as far, gives {big:.2f} of the light (0.75 to 1.3)",
        )
    rep.check(
        "light subtract",
        R["light_sub"]["info"].get("ran") is False,
        f"a subtracting light sends nothing: ran {R['light_sub']['info'].get('ran')}",
    )
    rep.check(
        "light with GI off",
        R["light_gi_off"]["info"] == {} and R["light_gi_off"].get("hash") == R["light_plain_off"].get("hash"),
        "no passes, and the picture is the one without gi_contribute",
    )
    s, n = R["light_shadow"].get("texels", []), R["light_noshadow"].get("texels", [])
    if len(s) == 2 and len(n) == 2:
        lit = sum(t[2] for t in n)
        dark = sum(t[2] for t in s)
        rep.check(
            "light shadow",
            lit > 1e-4 and dark <= lit * 0.05,
            f"capture behind the wall: {dark:.5f} with shadows, {lit:.5f} without",
        )
    else:
        rep.check("light shadow", False, "the capture was not read back")


def check_occluders(rep, R, mutate):
    R = dict(R)
    if mutate == "o_wall":
        R["occ_wall"] = R["occ_open"]
    if mutate == "o_line":
        R["occ_line"] = R["occ_open"]
    if mutate == "o_alpha0":
        R["occ_alpha0"] = R["occ_wall"]
    if mutate == "o_mask0":
        R["occ_mask0"] = R["occ_wall"]
    if mutate == "o_light":
        R["light_wall"] = R["light_wall_open"]
    if mutate == "o_texel":
        R["occ_white"] = R["occ_wall"]

    check_leak(rep, "occluder", R["occ_wall"], R["occ_open"], 0.20, (0.80, 1.25))
    check_leak(rep, "occluder line", R["occ_line"], R["occ_open"], 0.20, (0.80, 1.25))
    for name, key in (("occluder of no opacity", "occ_alpha0"), ("occluder of no mask", "occ_mask0")):
        behind = leak_numbers(R[key], R["occ_open"])["behind"] if R[key].get("samples") else float("nan")
        rep.check(name, behind > 0.95, f"{behind * 100:.1f} % of the light gets through (more than 95 %)")
    # The capture of an occluder: its color (linear) times the bounce, opaque. White and not an SDF collider.
    t = R["occ_white"].get("texels", [])
    if len(t) == 1:
        got = t[0][2:6]
        want = [BOUNCE, BOUNCE, BOUNCE, 1.0]
        rep.check(
            "occluder capture",
            max(abs(got[i] - want[i]) for i in range(4)) <= 0.006,
            f"got ({', '.join(f'{v:.4f}' for v in got)}) want ({', '.join(f'{v:.4f}' for v in want)})",
        )
    else:
        rep.check("occluder capture", False, "the capture was not read back")
    check_occluder_batch(rep, R, mutate)
    a, b = probe_sum(R["light_wall"]), probe_sum(R["light_wall_open"])
    rep.check("light behind an occluder", b > 0.01 and a <= b * 0.2, f"{a:.4f} behind the wall, {b:.4f} without")


# The occluders' one draw and the uploads of their buffer (board task 928). Each changed run changes its occluder mid run: the
# light must end up as with the occluder that was there from the start, after exactly one more upload.
def check_occluder_batch(rep, R, mutate):
    R = dict(R)
    if mutate == "o_stale":
        R["occ_moved"] = R["occ_open"]
    for name, uploads in (
        ("occ_many", 1),
        ("occ_moved", 2),
        ("occ_reshaped", 2),
        ("occ_recolor", 2),
        ("occ_camera", 1),
    ):
        info = R[name]["info"]
        got = (info.get("occluder_draws"), R[name].get("uploads"))
        want = (22 if mutate == "o_draws" else 1, uploads + (1 if mutate == "o_uploads" else 0))
        rep.check(f"{name} counts", got == want, f"{got[0]} draws and {got[1]} uploads (want {want[0]} and {want[1]})")
        if name != "occ_many":
            check_leak(rep, f"{name} light", R[name], R["occ_open"], 0.20, (0.80, 1.25))
    t = R["occ_recolor"].get("texels", [])
    got = t[0][2:6] if len(t) == 1 else []
    rep.check(
        "occluder over another",
        len(got) == 4 and max(abs(got[i] - [BOUNCE, BOUNCE, BOUNCE, 1.0][i]) for i in range(4)) <= 0.006,
        f"got {[round(v, 4) for v in got]} (the later one's white, times the bounce)",
    )


# ------------------------------------------------------------------------------ consumption (phase 9)

ALBEDO = round(0.3 * 255) / 255.0  # the gray of the receiver boxes after the 8 bit picture
EMIT_SCALE = 0.25
TOL8 = 3.0 / 255.0


def pix(run):
    """[(x, y, (r, g, b), bins)] of a consume run."""
    return [((e[0], e[1]), tuple(e[2:5]), b) for e, b in run.get("pixels", [])]


def delta(run, base=ALBEDO):
    return [tuple(c - base for c in p[1]) for p in pix(run)]


def mean_bins(bins, k):
    return sum(bins[j * 3 + k] for j in range(4)) * 0.25


def normal_bins(bins, k, normal):
    s = 0.0
    for j in range(4):
        sx = -0.5 if j in (1, 2) else 0.5
        sy = -0.5 if j >= 2 else 0.5
        w = max(normal[0] * sx + normal[1] * sy + normal[2] * 0.70710678, 0.0) * 0.35355339
        s += w * bins[j * 3 + k]
    return s


def check_consume(rep, R, mutate, center):
    need = (
        "consume_single",
        "consume_half",
        "consume_zero",
        "consume_off",
        "consume_plain",
        "consume_mask1",
        "consume_mask3",
        "consume_wall",
        "consume_wall_open",
        "consume_wall_tiles",
        "consume_wall_tiles_none",
        "consume_z_emitter_front",
        "consume_z_occluder_front",
        "consume_normal_right",
        "consume_normal_left",
        "consume_flat_right",
    )
    if any(n not in R for n in need):
        rep.check("consume runs", False, "missing " + ", ".join(n for n in need if n not in R))
        return
    R = dict(R)
    if mutate == "c_strength":
        R["consume_half"] = R["consume_single"]
    if mutate == "c_zero":
        R["consume_zero"] = R["consume_single"]
    if mutate == "c_off":
        R["consume_off"] = R["consume_single"]
    if mutate == "c_offhash":
        R["consume_off"] = dict(R["consume_off"], hash=R["consume_single"]["hash"])
    if mutate == "c_mask1":
        R["consume_mask1"] = R["consume_mask3"]
    if mutate == "c_mask3":
        R["consume_mask3"] = R["consume_mask1"]
    if mutate == "c_wall":
        R["consume_wall"] = R["consume_wall_open"]
    if mutate == "c_tiles":
        R["consume_wall_tiles"] = R["consume_wall_tiles_none"]
    if mutate == "c_z":
        R["consume_z_emitter_front"], R["consume_z_occluder_front"] = (
            R["consume_z_occluder_front"],
            R["consume_z_emitter_front"],
        )
    if mutate == "c_normal":
        R["consume_normal_right"] = R["consume_flat_right"]
    if mutate == "c_normal_left":
        R["consume_normal_left"] = R["consume_normal_right"]

    # (a) the shader's formula: base + base * mean of the bins, for every receiver and channel
    single = R["consume_single"]
    scale = 1.5 if mutate == "c_formula" else 1.0
    worst = 0.0
    n = 0
    for (pos, rgb, bins), d in zip(pix(single), delta(single)):
        if not bins:
            continue
        for k in range(3):
            pred = ALBEDO * mean_bins(bins, k) * scale
            err = abs(d[k] - pred)
            worst = max(worst, err - 0.03 * abs(pred))
            n += 1
    rep.check(
        "consume formula",
        n > 0 and worst <= TOL8,
        f"{n} channels of receivers, largest error beyond 3 % is {worst * 255:.2f} of 255 (limit {TOL8 * 255:.0f})",
    )

    # (b) the physics: the lit pixel against the emitter's mean radiance at its distance
    exponent = 2.0 if mutate == "c_physics" else 1.0
    ratios = []
    for (pos, rgb, bins), d in zip(pix(single), delta(single)):
        dist = math.hypot(pos[0] + 0.5 - center[0], pos[1] + 0.5 - center[1])
        f = medium_mean(dist) if exponent == 1.0 else (RADIUS / dist) ** exponent * RADIUS
        for k in range(2):
            want = ALBEDO * EMIT[k] * EMIT_SCALE * f
            ratios.append(d[k] / want)
    bias = mean(ratios)
    rep.check(
        "consume physics",
        bool(ratios) and all(0.70 <= r <= 1.40 for r in ratios) and 0.9 <= bias <= 1.25,
        f"{len(ratios)} receivers: ratio to the emitter's mean radiance from {min(ratios):.2f} to {max(ratios):.2f}, mean {bias:.2f} (each within 0.70 to 1.40, mean 0.90 to 1.25)",
    )
    rep.check("consume lit", min(max(d) for d in delta(single)) > 0.02, "every receiver is brighter than without GI")

    # (c) strength
    ds, dh, dz = delta(single), delta(R["consume_half"]), delta(R["consume_zero"])
    rat = [h[0] / s[0] for s, h in zip(ds, dh) if s[0] > 0.05]
    rep.check(
        "consume strength half",
        bool(rat) and all(abs(r - 0.5) < 0.06 for r in rat),
        f"half the strength gives {min(rat):.2f} to {max(rat):.2f} of the light (want 0.5)",
    )
    rep.check(
        "consume strength zero", max(max(abs(v) for v in d) for d in dz) <= 1.5 / 255.0, "no strength adds nothing"
    )

    # (h) off
    off, plain = R["consume_off"], R["consume_plain"]
    rep.check(
        "consume off picture",
        off["hash"] == plain["hash"],
        "GI off with items marked is the picture of the scene with nothing marked, bit for bit",
    )
    rep.check(
        "consume off pixels",
        [p[1] for p in pix(off)] == [p[1] for p in pix(plain)]
        and max(max(abs(v) for v in d) for d in delta(off)) <= 1.5 / 255.0,
        "the receivers keep their color",
    )

    # (d) masks: layer 1 receivers lit, layer 2 only when the environment lets them in
    m1, m3 = delta(R["consume_mask1"]), delta(R["consume_mask3"])
    l1 = [d[0] for d in m1[:4]]
    l2_off = [d[0] for d in m1[4:]]
    l2_on = [d[0] for d in m3[4:]]
    rep.check(
        "consume mask lit", min(l1) > 0.02, f"layer 1 receivers gain {min(l1) * 255:.0f} to {max(l1) * 255:.0f} of 255"
    )
    rep.check(
        "consume mask out",
        max(abs(v) for v in l2_off) <= 1.5 / 255.0,
        "layer 2 receivers stay unlit while the environment's mask is 1",
    )
    rep.check(
        "consume mask in",
        all(abs(b - a) <= 0.15 * a + TOL8 for a, b in zip(l1, l2_on)) and min(l2_on) > 0.02,
        f"with the mask 3 layer 2 receivers gain {min(l2_on) * 255:.0f} to {max(l2_on) * 255:.0f}, as the layer 1 ones do",
    )

    # (e) a wall
    w, o = R["consume_wall"], R["consume_wall_open"]

    def side(run, which):
        return sum(d[0] for (pos, _, _), d in zip(pix(run), delta(run)) if which(pos[0]))

    behind = side(w, lambda x: x > 230) / max(side(o, lambda x: x > 230), 1e-9)
    front = side(w, lambda x: x < 195) / max(side(o, lambda x: x < 195), 1e-9)
    rep.check(
        "consume wall behind",
        behind <= 0.2,
        f"{behind * 100:.1f} % of the open scene's light reaches the receivers behind the wall (limit 20 %)",
    )
    rep.check("consume wall front", 0.8 <= front <= 1.2, f"{front * 100:.1f} % in front of it (80 to 120 %)")

    # (e2) the wall made of tiles: a TileMapLayer's gi_mode reaches its quadrants' canvas items
    tw, tn = R["consume_wall_tiles"], R["consume_wall_tiles_none"]
    t_behind = side(tw, lambda x: x > 230) / max(side(o, lambda x: x > 230), 1e-9)
    n_behind = side(tn, lambda x: x > 230) / max(side(o, lambda x: x > 230), 1e-9)
    rep.check(
        "consume tile wall behind",
        t_behind <= 0.2,
        f"{t_behind * 100:.1f} % of the open scene's light reaches the receivers behind a wall of tiles marked Occluder (limit 20 %)",
    )
    rep.check(
        "consume tile wall none",
        n_behind >= 0.8,
        f"{n_behind * 100:.1f} % reaches them past the same tiles left at None (at least 80 %)",
    )

    # (f) z: an emitting box over an occluding one lights the receivers like a glowing surface, the other way round it is hidden
    ef, of = delta(R["consume_z_emitter_front"]), delta(R["consume_z_occluder_front"])
    ok = True
    detail = []
    for (pos, _, _), d in zip(pix(R["consume_z_emitter_front"]), ef):
        dist = pos[0] + 0.5 - 140.0  # from the box's front face (x = 140)
        want = ALBEDO * EMIT[0] * EMIT_SCALE * 2.0 * 2.0 * math.atan(20.0 / dist) / (2.0 * math.pi)
        ok = ok and abs(d[0] - want) <= 0.25 * want + TOL8
        detail.append(f"{d[0] * 255:.0f}/{want * 255:.0f}")
    rep.check("consume z emitter front", ok, "lit pixel levels over the surface formula's: " + " ".join(detail))
    rep.check(
        "consume z occluder front",
        max(abs(d[0]) for d in of) <= 1.5 / 255.0,
        "an occluder drawn over the emitter hides it",
    )

    # (g) normals
    nr, nl, fr = R["consume_normal_right"], R["consume_normal_left"], R["consume_flat_right"]
    (pos, _rgb, bins), d = pix(nr)[0], delta(nr)[0]
    want = [ALBEDO * normal_bins(bins, k, (1.0, 0.0, 0.0)) for k in range(3)]
    rep.check(
        "consume normal formula",
        all(abs(d[k] - want[k]) <= 0.05 * abs(want[k]) + TOL8 for k in range(3)),
        f"lit pixel {[round(v * 255) for v in d]} against the formula's {[round(v * 255) for v in want]}",
    )
    ratio = delta(nr)[0][0] / max(delta(fr)[0][0], 1e-9)
    rep.check(
        "consume normal toward",
        0.55 <= ratio <= 0.85,
        f"a normal facing the emitter takes {ratio:.2f} of what a flat receiver does (cos 45 degrees = 0.71)",
    )
    away = delta(nl)[0][0]
    rep.check(
        "consume normal away",
        away <= 2.0 / 255.0 and delta(nr)[0][0] > 0.02,
        f"a normal facing away from the emitter gains {away * 255:.1f} of 255",
    )


def check_leak_runs(rep, R, mutate):
    if "leak" not in R or "leak_kept" not in R:
        rep.check("leak runs", False, "missing")
        return
    freed, kept = dict(R["leak"]), dict(R["leak_kept"])
    if mutate == "c_leak":
        freed = kept
    grown = freed["with_gi"] - freed["before"]
    back = freed["with_gi"] - freed["after"]
    rep.check(
        "gi memory seen",
        freed["ran"] and grown > 1 << 20,
        f"a viewport with GI holds {grown / 1048576:.1f} MiB of textures",
    )
    rep.check(
        "gi memory freed",
        back >= 0.8 * grown,
        f"{back / 1048576:.1f} of those {grown / 1048576:.1f} MiB come back when the viewport is freed (want 80 %)",
    )
    kgrown = kept["with_gi"] - kept["before"]
    kback = kept["with_gi"] - kept["after"]
    rep.check(
        "gi memory control",
        kback <= 0.2 * kgrown,
        f"a viewport that is kept gives back {kback / 1048576:.1f} of {kgrown / 1048576:.1f} MiB (want under 20 %)",
    )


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
