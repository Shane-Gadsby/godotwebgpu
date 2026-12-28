#!/usr/bin/env python3
"""The numpy reference for Environment's scene grading (board task 1109), and the cases it is checked with.

    model.py gen <project dir>          writes cases.json
    model.py check <cases.json> <frames.bin> [--peak P] [--expect-fail]
    model.py check-png <cases.json> <dir of case_<n>.png>
    model.py same <frames.bin> <other frames.bin>   the cases named off and neutral must be bit for bit equal

Sources of the grade's formulas: OpenColorIO's ExposureContrastTransform, linear style (contrast around 18% gray); the
ASC Color Decision List 1.2 (slope = gain, offset, power = 1 / gamma, saturation); the GLSL specification's smoothstep;
the 0.09 and 0.5 blend points of Unreal Engine's documented Color Grading panel. The ACEScg curve chain is that of
tonemap_working_space/main.gd (the ACES reference implementation and Unreal's documented Film curve).
"""

import json
import struct
import sys
from typing import Any

import numpy as np

COLUMNS = 12
LEVELS = [0.005, 0.02, 0.05, 0.09, 0.14, 0.18, 0.3, 0.5, 0.75, 1.0, 3.0, 16.0]
HUES = [(1, 1, 1), (1, 0.05, 0.02), (0.1, 1, 0.15), (0.05, 0.25, 1), (0.6, 0.35, 0.25), (0.02, 0.9, 1.0)]
COLOURS = [[float(np.float16(h * level)) for h in hue] for hue in HUES for level in LEVELS]

LINEAR, CUSTOM = 0, 5
REC709, ACESCG = 0, 1
RANGES = ["", "shadows_", "midtones_", "highlights_"]
NEUTRAL = {"saturation": [1, 1, 1], "contrast": [1, 1, 1], "gamma": [1, 1, 1], "gain": [1, 1, 1], "offset": [0, 0, 0]}
DEFAULTS: dict[str, Any] = {
    "tonemap_mode": LINEAR,
    "tonemap_custom_working_space": REC709,
    "scene_grading_enabled": False,
    "scene_grading_shadows_max": 0.09,
    "scene_grading_highlights_min": 0.5,
}
for r in RANGES:
    for p, v in NEUTRAL.items():
        DEFAULTS["scene_grading_" + r + p] = v
CHANGES = {
    "saturation": [0.3, 1.0, 1.6],
    "contrast": [1.4, 1.2, 0.8],
    "gamma": [1.5, 1.0, 0.7],
    "gain": [0.6, 0.9, 1.3],
    "offset": [0.02, -0.01, 0.04],
}


def cases():
    out = [{"name": "off", "settings": {}}, {"name": "neutral", "settings": {"scene_grading_enabled": True}}]

    def add(name, **settings):
        s = {"scene_grading_enabled": True}
        s.update(settings)
        out.append({"name": name, "settings": s})

    for r in RANGES:
        for p, v in CHANGES.items():
            add(r + p, **{"scene_grading_" + r + p: v})
    mixed = {}
    for i, r in enumerate(RANGES):
        for p, v in CHANGES.items():
            mixed["scene_grading_" + r + p] = (
                [float(np.round(1 + (x - 1) * 0.4 * (1 if i % 2 == 0 else -1), 4)) for x in v]
                if p != "offset"
                else [x * (0.5 if i % 2 == 0 else -0.3) for x in v]
            )
    add("all", **mixed)
    add(
        "blend_points",
        scene_grading_shadows_max=0.3,
        scene_grading_highlights_min=0.8,
        scene_grading_shadows_gain=[2, 1, 0.5],
        scene_grading_highlights_saturation=[0, 0, 0],
    )
    add(
        "overlap",
        scene_grading_shadows_max=1.0,
        scene_grading_highlights_min=0.02,
        scene_grading_shadows_gain=[2, 1, 0.5],
        scene_grading_highlights_gain=[0.5, 1, 2],
    )
    add("disabled_keeps_values", scene_grading_enabled=False, scene_grading_gain=[0.2, 0.2, 0.2])
    for space, label in ((REC709, "rec709"), (ACESCG, "acescg")):
        add(
            "custom_" + label + "_ungraded",
            tonemap_mode=CUSTOM,
            tonemap_custom_working_space=space,
            scene_grading_enabled=False,
        )
        add("custom_" + label + "_all", tonemap_mode=CUSTOM, tonemap_custom_working_space=space, **mixed)
        add(
            "custom_" + label + "_saturation",
            tonemap_mode=CUSTOM,
            tonemap_custom_working_space=space,
            scene_grading_saturation=[1.8, 1.8, 1.8],
        )
    return out


SRGB_AP1 = np.array([
    [0.6130974024, 0.3395231462, 0.0473794514],
    [0.0701937225, 0.9163538791, 0.0134523985],
    [0.0206155929, 0.1095697729, 0.8698146342],
])
AP1_SRGB = np.array([
    [1.7050509927, -0.6217921207, -0.0832588720],
    [-0.1302564175, 1.1408047366, -0.0105483191],
    [-0.0240033568, -0.1289689761, 1.1529723329],
])
AP1_AP0 = np.array([
    [0.6954522414, 0.1406786965, 0.1638690622],
    [0.0447945634, 0.8596711185, 0.0955343182],
    [-0.0055258826, 0.0040252103, 1.0015006723],
])
AP0_AP1 = np.array([
    [1.4514393161, -0.2365107469, -0.2149285693],
    [-0.0765537734, 1.1762296998, -0.0996759264],
    [0.0083161484, -0.0060324498, 0.9977163014],
])
BLUE = np.array([[0.9386393778, 0.0, 0.0613606221], [0.0, 0.8307941329, 0.1692058671], [0.0, 0.0, 1.0]])
AP1_Y = np.array([0.2722287168, 0.6740817658, 0.0536895174])
REC709_Y = np.array([0.2126, 0.7152, 0.0722])


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def grade(c, s, acescg):
    """c: (n, 3) scene-linear Rec. 709; returns the same space."""
    weights = REC709_Y
    if acescg:
        c = c @ SRGB_AP1.T
        weights = AP1_Y
    y = c @ weights
    lo = s["scene_grading_highlights_min"]
    shadows = 1 - smoothstep(0, max(s["scene_grading_shadows_max"], 1e-5), y)
    highlights = smoothstep(lo, max(1.0, lo + 1e-5), y)
    w = np.stack([shadows, np.maximum(1 - shadows - highlights, 0), highlights], 1)
    w /= w.sum(1, keepdims=True)
    params = {}
    for p in NEUTRAL:
        total = np.array(s["scene_grading_" + p], float)
        per_range = []
        for r in RANGES[1:]:
            part = np.array(s["scene_grading_" + r + p], float)
            value = total + part if p == "offset" else total * part
            # Gamma is blended as the power it stands for, 1 / gamma.
            per_range.append(1 / np.maximum(value, 0.01) if p == "gamma" else value)
        params[p] = w @ np.array(per_range)
    v = np.maximum(c, 0)
    v = np.power(np.maximum(v / 0.18, 1e-20), params["contrast"]) * 0.18
    v = np.maximum(v * params["gain"] + params["offset"], 0)
    v = np.where(v <= 0, 0, np.power(np.maximum(v, 1e-20), params["gamma"]))
    lum = (v @ weights)[:, None]
    v = np.maximum(lum + (v - lum) * params["saturation"], 0)
    return v @ AP1_SRGB.T if acescg else v


def curve(x, peak):
    slope, toe, shoulder, black, white, knee = 0.88, 0.55, 0.26, 0.0, 0.04, 0.5
    ts = max(1 + black - toe, 1e-4)
    ss = max(1 + white - shoulder, 1e-4)
    b = (0.18 - (1 - toe)) / ts
    l_toe = np.log10(0.18) - ts / slope * 0.5 * np.log((1 + b) / (1 - b))
    a = (1 - toe) / slope - l_toe
    l_shoulder = shoulder / slope - a
    lo, hi = min(l_toe, l_shoulder), max(l_toe, l_shoulder)
    lx = np.log10(np.maximum(x, 1e-10))
    line = slope * (lx + a)
    toe_v = np.where(lx >= l_toe, line, (1 - toe) + ts * np.tanh(np.clip(slope / ts * (lx - l_toe), -10, 10)))
    sh_v = np.where(lx > l_shoulder, shoulder + ss * np.tanh(np.clip(slope / ss * (lx - l_shoulder), -10, 10)), line)
    t = np.clip((lx - lo) / max(hi - lo, 1e-6), 0, 1)
    y = np.clip(toe_v + (sh_v - toe_v) * t * t * (3 - 2 * t), 0, 1)
    if peak > 1:
        u = np.maximum(y - knee, 0) / (1 - knee)
        p0 = (1 - knee) / (peak - knee)
        e = 3 * u * u - 2 * u**3 + p0 * u * (1 - u) * (1 - 2 * u) - 3 * u * u * (1 - u)
        y = np.where(y > knee, knee + (peak - knee) * e, y)
    return y


def aces_saturation(c):
    hi, lo = c.max(1), c.min(1)
    return (np.maximum(hi, 1e-10) - np.maximum(lo, 1e-10)) / np.maximum(hi, 1e-2)


def acescg_chain(x, peak):
    ap1 = x @ SRGB_AP1.T
    ap1 = ap1 @ BLUE.T
    ap0 = np.maximum(ap1 @ AP1_AP0.T, 0)
    r, g, b = ap0.T
    chroma = np.sqrt(np.maximum(b * (b - g) + g * (g - r) + r * (r - b), 0))
    yc = (r + g + b + 1.75 * chroma) / 3
    q = (aces_saturation(ap0) - 0.4) / 0.2
    t = np.maximum(1 - np.abs(q / 2), 0)
    gain = 0.05 * (1 + np.sign(q) * (1 - t * t)) / 2
    gain = np.where(yc >= 0.16, 0, np.where(yc > 2 / 3 * 0.08, gain * (0.08 / np.maximum(yc, 1e-9) - 0.5), gain))
    ap0 = ap0 * (1 + gain)[:, None]
    r, g, b = ap0.T
    hx, hy = 2 * r - g - b, np.sqrt(3) * (g - b)
    hue = np.where((hx == 0) & (hy == 0), 0, np.degrees(np.arctan2(hy, hx)))
    k = (hue + 67.5) * 4 / 135
    u = k - np.floor(k)
    basis = np.select(
        [(k > 0) & (k < 1), (k >= 1) & (k < 2), (k >= 2) & (k < 3), (k >= 3) & (k < 4)],
        [u**3, -3 * u**3 + 3 * u**2 + 3 * u + 1, 3 * u**3 - 6 * u**2 + 4, (1 - u) ** 3],
        0,
    )
    ap0[:, 0] = r + basis / 6 * 1.5 * aces_saturation(ap0) * (0.03 - r) * (1 - 0.82)
    ap1 = np.maximum(ap0 @ AP0_AP1.T, 0)
    lum = (ap1 @ AP1_Y)[:, None]
    ap1 = np.maximum(lum + (ap1 - lum) * 0.96, 0)
    y = curve(ap1, peak)
    lum = (y @ AP1_Y)[:, None]
    y = np.maximum(lum + (y - lum) * 0.93, 0)
    return np.clip(y @ AP1_SRGB.T, 0, peak)


def model(case, defaults, colours, peak):
    s = dict(defaults)
    s.update(case["settings"])
    x = np.array(colours, float)
    custom = s["tonemap_mode"] == CUSTOM
    acescg = custom and s["tonemap_custom_working_space"] == ACESCG
    if s["scene_grading_enabled"] and case["name"] != "neutral":
        x = grade(x, s, acescg)
    if acescg:
        return acescg_chain(x, peak)
    if custom:
        return curve(np.maximum(x, 0), peak)
    return x


def read_frames(path, count):
    data = open(path, "rb").read()
    at = 0
    frames = []
    for _ in range(count):
        w, h = struct.unpack_from("<II", data, at)
        at += 8
        frames.append(np.frombuffer(data, np.float32, w * h * 4, at).reshape(h, w, 4))
        at += w * h * 16
    return frames


def patches(img, columns, count):
    rows = count // columns
    h, w = img.shape[:2]
    ys = ((np.arange(rows) + 0.5) * h / rows).astype(int)
    xs = ((np.arange(columns) + 0.5) * w / columns).astype(int)
    return img[np.ix_(ys, xs)][..., :3].reshape(count, 3)


def srgb(x):
    return np.where(x < 0.0031308, 12.92 * x, 1.055 * np.power(np.maximum(x, 0), 1 / 2.4) - 0.055)


def compat_readback(v):
    """What a Compatibility HDR 2D frame reads back for the linear value v: the frame holds it sRGB-encoded (exact curve)
    and drivers/gles3/shaders/srgb_inc.glsl's cubic approximation decodes it, which overshoots above 1.0."""
    e = np.where(v < 0.0031308, 12.92 * v, 1.055 * np.power(np.maximum(v, 0), 1 / 2.4) - 0.055)
    d = e * np.maximum(e * (e * 0.305306011 + 0.682171111) + 0.012522878, np.maximum(e * 0.63 + 0.039, 0.081))
    return np.where(v > 1, d, v)


def r11g11b10(colours):
    """What Compatibility's R11F_G11F_B10F frame keeps of a linear colour: 6, 6 and 5 mantissa bits, cut short."""
    c = np.array(colours, float)
    exponent = np.floor(np.log2(np.maximum(c, 2.0**-14)))
    step = 2.0 ** (exponent - np.array([6, 6, 5]))
    return (np.floor(c / step) * step).tolist()


def report(data, got_frames, peak, png, compat=False, webgl=False):
    # 8 bit screenshot steps allowed; WebGL 2's packed float frame adds a step to the dark blues.
    steps = 3.0 if webgl else 2.0
    failures = 0
    colours = data["colours"]
    for case, img in zip(data["cases"], got_frames):
        got = patches(img, data["columns"], len(data["colours"]))
        source = colours
        # A graded frame goes through Compatibility's post pass, from a R11F_G11F_B10F frame.
        if (
            webgl
            and case["settings"].get("scene_grading_enabled")
            and case["name"] not in ("neutral", "disabled_keeps_values")
        ):
            source = r11g11b10(colours) if not case["name"].endswith("_ungraded") else colours
        expected = model(case, data["defaults"], source, peak)
        if compat:
            expected = compat_readback(expected)
        if png:
            # An 8 bit screenshot of the canvas: clipped and sRGB encoded.
            expected = srgb(np.clip(expected, 0, 1)) * 255
            error = np.abs(got - expected) - steps
            shown = np.abs(got - expected).max()
        else:
            # A half float frame: 0.003 plus 1%.
            error = np.abs(got - expected) - (0.003 + 0.01 * np.abs(expected))
            shown = (np.abs(got - expected) / (0.3 + np.abs(expected))).max()
        bad = int((error > 0).any(1).sum())
        worst = int(error.max(1).argmax())
        ok = bad == 0
        failures += not ok
        line = "SG {} {:<28} worst {:.4f}".format("PASS" if ok else "FAIL", case["name"], shown)
        if not ok:
            line += f"  {bad} patches, e.g. scene {colours[worst]} got {np.round(got[worst], 4)} expected {np.round(expected[worst], 4)}"
        print(line)
    print("SG checked {} cases, {} failed".format(len(data["cases"]), failures))
    return failures


def main():
    command = sys.argv[1]
    if command == "gen":
        with open(sys.argv[2] + "/cases.json", "w") as f:
            json.dump({"columns": COLUMNS, "colours": COLOURS, "defaults": DEFAULTS, "cases": cases()}, f)
        return 0
    if command == "check":
        data = json.load(open(sys.argv[2]))
        peak = float(sys.argv[sys.argv.index("--peak") + 1]) if "--peak" in sys.argv else 1.0
        failures = report(
            data, read_frames(sys.argv[3], len(data["cases"])), peak, False, "--compatibility" in sys.argv
        )
        return int((failures == 0) == ("--expect-fail" in sys.argv))
    if command == "check-png":
        from PIL import Image

        data = json.load(open(sys.argv[2]))
        frames = [
            np.asarray(Image.open(f"{sys.argv[3]}/case_{i}.png").convert("RGB"), float)
            for i in range(len(data["cases"]))
        ]
        failures = report(data, frames, 1.0, True, webgl="--webgl" in sys.argv)
        names = [c["name"] for c in data["cases"]]
        same = np.array_equal(frames[names.index("off")], frames[names.index("neutral")])
        print("SG %s neutral is bit for bit off" % ("PASS" if same else "FAIL"))
        return int(failures > 0 or not same)
    if command == "same":
        data = json.load(open(sys.argv[2]))
        a, b = (read_frames(p, len(data["cases"])) for p in sys.argv[3:5])
        names = [c["name"] for c in data["cases"]]
        failures = 0
        for name in sys.argv[5:]:
            i = names.index(name.split(":")[0])
            j = names.index(name.split(":")[-1])
            same = a[i].tobytes() == b[j].tobytes()
            failures += not same
            print("SG {} {} bit for bit".format("PASS" if same else "FAIL", name))
        return int(failures > 0)
    raise SystemExit("unknown command " + command)


if __name__ == "__main__":
    sys.exit(main())
