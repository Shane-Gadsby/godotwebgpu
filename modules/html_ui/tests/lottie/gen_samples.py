#!/usr/bin/env python3
"""Writes the hand-made Lottie samples in samples/ (CC0: made for this repo, no third-party artwork).

    python3 gen_samples.py

circle.json   a red circle moving left to right (the fixture the task asks for), two markers
loader.json   a rotating arc: stroke, trim path, eased keyframes, a layer rotation (the typical icon animation)
heart.json    a bezier path with a fill colour, a scale pulse and an opacity change
tiles.json    rounded rectangles with a linear gradient, group transforms and a rotation
"""

import json
import os

HERE = os.path.dirname(os.path.abspath(__file__))


def static(v):
    return {"a": 0, "k": v}


def kf(frames, ease=None):
    """frames: [(t, value)], the last one has no easing. ease: None is linear, else (ox, oy, ix, iy)."""
    out = []
    for n, (t, v) in enumerate(frames):
        k = {"t": t, "s": v if isinstance(v, list) else [v]}
        if n < len(frames) - 1:
            if ease is None:
                k["i"] = {"x": [1], "y": [1]}
                k["o"] = {"x": [0], "y": [0]}
            else:
                ox, oy, ix, iy = ease
                k["i"] = {"x": [ix], "y": [iy]}
                k["o"] = {"x": [ox], "y": [oy]}
        out.append(k)
    return {"a": 1, "k": out}


def kf_pos(frames):
    out = []
    for n, (t, v) in enumerate(frames):
        k = {"t": t, "s": v}
        if n < len(frames) - 1:
            k["i"] = {"x": 1, "y": 1}
            k["o"] = {"x": 0, "y": 0}
        out.append(k)
    return {"a": 1, "k": out}


def transform(p=(0, 0), a=(0, 0), s=(100, 100), r=0, o=100):
    return {
        "ty": "tr",
        "p": p if isinstance(p, dict) else static(list(p)),
        "a": static(list(a)),
        "s": s if isinstance(s, dict) else static(list(s)),
        "r": r if isinstance(r, dict) else static(r),
        "o": o if isinstance(o, dict) else static(o),
        "sk": static(0),
        "sa": static(0),
    }


def layer(ind, name, shapes, p=(0, 0, 0), a=(0, 0, 0), s=(100, 100, 100), r=0, o=100, op=60):
    return {
        "ddd": 0,
        "ind": ind,
        "ty": 4,
        "nm": name,
        "sr": 1,
        "ks": {
            "o": o if isinstance(o, dict) else static(o),
            "r": r if isinstance(r, dict) else static(r),
            "p": p if isinstance(p, dict) else static(list(p)),
            "a": static(list(a)),
            "s": s if isinstance(s, dict) else static(list(s)),
        },
        "ao": 0,
        "shapes": shapes,
        "ip": 0,
        "op": op,
        "st": 0,
        "bm": 0,
    }


def comp(name, w, h, fr, op, layers, markers=None):
    d = {
        "v": "5.7.0",
        "fr": fr,
        "ip": 0,
        "op": op,
        "w": w,
        "h": h,
        "nm": name,
        "ddd": 0,
        "assets": [],
        "layers": layers,
    }
    if markers:
        d["markers"] = [{"tm": t, "cm": n, "dr": dr} for (n, t, dr) in markers]
    return d


def fill(rgb, o=100):
    return {
        "ty": "fl",
        "c": rgb if isinstance(rgb, dict) else static(list(rgb) + [1]),
        "o": static(o),
        "r": 1,
        "nm": "Fill",
    }


def ellipse(w, h, p=(0, 0)):
    return {"ty": "el", "d": 1, "s": static([w, h]), "p": static(list(p)), "nm": "Ellipse"}


def group(items, name="Group"):
    return {"ty": "gr", "it": items, "nm": name}


circle = comp(
    "circle",
    100,
    100,
    30,
    60,
    [
        layer(
            1,
            "dot",
            [group([ellipse(24, 24), fill((1, 0, 0)), transform()])],
            p=kf_pos([(0, [20, 50, 0]), (60, [80, 50, 0])]),
        ),
    ],
    markers=[("first", 0, 30), ("second", 30, 30)],
)

loader = comp(
    "loader",
    64,
    64,
    30,
    60,
    [
        layer(
            1,
            "arc",
            [
                group([
                    ellipse(40, 40),
                    {
                        "ty": "tm",
                        "s": static(0),
                        "e": kf([(0, 8), (30, 70), (60, 8)], ease=(0.4, 0, 0.6, 1)),
                        "o": static(0),
                        "m": 1,
                        "nm": "Trim",
                    },
                    {
                        "ty": "st",
                        "c": static([0.1, 0.4, 0.9, 1]),
                        "o": static(100),
                        "w": static(6),
                        "lc": 2,
                        "lj": 2,
                        "nm": "Stroke",
                    },
                    transform(),
                ])
            ],
            p=(32, 32, 0),
            r=kf([(0, 0), (60, 360)]),
        ),
    ],
)

# A heart from four cubic segments; tangents are relative to their vertex.
heart_path = {
    "c": True,
    "v": [[0, 14], [-16, -3], [0, -8], [16, -3]],
    "i": [[10, -8], [0, 10], [-12, -8], [0, -12]],
    "o": [[-10, -8], [0, -12], [12, -8], [0, 10]],
}
heart = comp(
    "heart",
    64,
    64,
    30,
    60,
    [
        layer(
            1,
            "heart",
            [
                group([
                    {"ty": "sh", "ks": static(heart_path), "nm": "Path"},
                    fill(
                        kf(
                            [(0, [0.9, 0.1, 0.2, 1]), (30, [1, 0.5, 0.6, 1]), (60, [0.9, 0.1, 0.2, 1])],
                            ease=(0.4, 0, 0.6, 1),
                        ),
                        100,
                    ),
                    transform(),
                ])
            ],
            p=(32, 34, 0),
            s=kf([(0, [100, 100, 100]), (30, [150, 150, 100]), (60, [100, 100, 100])], ease=(0.4, 0, 0.6, 1)),
            o=kf([(0, 70), (30, 100), (60, 70)]),
        ),
    ],
)

grad = {
    "ty": "gf",
    "t": 1,
    "s": static([-20, 0]),
    "e": static([20, 0]),
    "o": static(100),
    "r": 1,
    "g": {"p": 2, "k": static([0, 1, 0.8, 0.1, 1, 0.1, 0.4, 0.9])},
    "nm": "Gradient",
}
tiles = comp(
    "tiles",
    96,
    96,
    24,
    48,
    [
        layer(
            1,
            "tile a",
            [
                group([
                    {"ty": "rc", "d": 1, "s": static([36, 36]), "p": static([0, 0]), "r": static(8), "nm": "Rect"},
                    grad,
                    transform(),
                ])
            ],
            p=(30, 30, 0),
            r=kf([(0, 0), (48, 90)]),
            s=kf([(0, [100, 100, 100]), (24, [70, 70, 100]), (48, [100, 100, 100])]),
            op=48,
        ),
        layer(
            2,
            "tile b",
            [
                group([
                    {"ty": "rc", "d": 1, "s": static([36, 36]), "p": static([0, 0]), "r": static(18), "nm": "Rect"},
                    fill((0.95, 0.7, 0.1)),
                    transform(),
                ])
            ],
            p=(66, 66, 0),
            o=kf([(0, 100), (24, 40), (48, 100)]),
            op=48,
        ),
    ],
    markers=[("pulse", 12, 12)],
)

for name, doc in (("circle", circle), ("loader", loader), ("heart", heart), ("tiles", tiles)):
    with open(os.path.join(HERE, "samples", name + ".json"), "w") as f:
        json.dump(doc, f, separators=(",", ":"))
    print(f"samples/{name}.json")
