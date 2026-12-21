#!/usr/bin/env python3
"""Writes the hand-made Lottie samples in samples/ (CC0: made for this repo, no third-party artwork).

    python3 gen_samples.py

circle.json   a red circle moving left to right (the fixture the task asks for), two markers
loader.json   a rotating arc: stroke, trim path, eased keyframes, a layer rotation (the typical icon animation)
heart.json    a bezier path with a fill colour, a scale pulse and an opacity change
tiles.json    rounded rectangles with a linear gradient, group transforms and a rotation
circle.lottie the circle as a version 1 dotLottie (manifest.json, animations/circle.json)
text.json     a text layer drawn from embedded glyph outlines ("chars"): two letters made of straight edges, no font file
text_bad_glyph.json  the same with a fill inside each glyph, which no exporter writes (a robustness case)
bad_text_font.json  text_named.json whose text document has no font name (its "f" key is spelt "#"): ThorVG took the length of a null name (a crash)
bad_font_name.json  text_embedded.json whose font has no name (its "fName" key is spelt "#Name"): a null name in the font lookup (a crash), the font data unowned (a leak)
bad_font_data.json  text_embedded.json whose font data is three zero bytes (a data URI that is no font): the loader took no ownership of the data (a leak)
bad_mask_path.json  circle.json with a keyframed mask whose last keyframe has an end value ("e") that no frame follows: nothing owned its path (a leak)
bad_easing.json  loader.json with the "x" of one easing key spelt "#": the parser lost its place and kept a layer name twice (a leak)
bad_glyph_code.json  text.json whose second letter's glyph has no character code: ThorVG dropped it without freeing it (a leak)
bad_precomp_shapes.json  circle.json with its layer's type 0 (a precomp with no asset) that still holds shapes (read as layers: an overflow)
text_named.json  a text layer in a font that has a name and nothing else (drawn with the fallback font)
text_embedded.json  a text layer in a font held in the file as a data URI; boxes.ttf is that font (two glyphs: a box and a triangle)
font_file.lottie  a version 2 dotLottie with the same font as f/boxes.ttf
image.lottie  a version 2 dotLottie (a/, i/) whose one layer is a PNG kept as a file inside the zip
statemachine_extras.lottie  a version 2 dotLottie for the state machine background colour, SetTheme and OpenUrl
themed.lottie a version 2 dotLottie with a still circle whose colour and opacity are slots, three themes (t/), a state machine (s/)
              and a manifest that says autoplay, loop and speed 2
"""

import base64
import json
import os
import struct
import zipfile
import zlib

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


def glyph(ch, verts, with_fill=False):
    out = {
        "ch": ch,
        "size": 100,
        "style": "Regular",
        "w": 50,
        "fFamily": "Blocky",
        "data": {
            "shapes": [
                {
                    "ty": "gr",
                    "it": [
                        {
                            "ind": 0,
                            "ty": "sh",
                            "ks": {
                                "a": 0,
                                "k": {"i": [[0, 0]] * len(verts), "o": [[0, 0]] * len(verts), "v": verts, "c": True},
                            },
                        },
                    ],
                    "nm": "g",
                }
            ]
        },
    }
    if with_fill:  # not what an exporter writes: a glyph holds paths only (ThorVG used to crash on it)
        out["data"]["shapes"][0]["it"].append({"ty": "fl", "c": static([0, 0, 0]), "o": static(100), "r": 1})
    return out


text = comp("text", 120, 60, 30, 30, [])
text["fonts"] = {"list": [{"fName": "Blocky-Regular", "fFamily": "Blocky", "fStyle": "Regular", "ascent": 75}]}
text["chars"] = [
    glyph("I", [[0, 0], [0, -40], [14, -40], [14, 0]]),  # a bar
    glyph("L", [[0, 0], [0, -40], [14, -40], [14, -14], [40, -14], [40, 0]]),
]
text["layers"] = [
    {
        "ddd": 0,
        "ind": 1,
        "ty": 5,
        "nm": "words",
        "sr": 1,
        "ks": {
            "o": static(100),
            "r": static(0),
            "p": static([10, 50, 0]),
            "a": static([0, 0, 0]),
            "s": static([100, 100, 100]),
        },
        "ao": 0,
        "t": {
            "d": {
                "k": [
                    {
                        "s": {
                            "s": 100,
                            "f": "Blocky-Regular",
                            "t": "IL",
                            "j": 0,
                            "tr": 0,
                            "lh": 48,
                            "ls": 0,
                            "fc": [1, 0, 0],
                        },
                        "t": 0,
                    }
                ]
            },
            "p": {},
            "m": {"g": 1, "a": {"a": 0, "k": [0, 0]}},
            "a": [],
        },
        "ip": 0,
        "op": 30,
        "st": 0,
        "bm": 0,
    }
]


text_bad = json.loads(json.dumps(text))
text_bad["chars"] = [
    glyph("I", [[0, 0], [0, -40], [14, -40], [14, 0]], True),
    glyph("L", [[0, 0], [0, -40], [40, -14], [40, 0]], True),
]


def font_boxes():
    """samples/boxes.ttf: a font of two glyphs that cannot be mistaken for text, A a filled box and B a triangle (600 units wide, 1000 to the
    em). Built with fontTools when it is installed, else the file that is there stays."""
    path = os.path.join(HERE, "samples", "boxes.ttf")
    try:
        from fontTools.fontBuilder import FontBuilder
        from fontTools.pens.ttGlyphPen import TTGlyphPen
    except ImportError:
        return open(path, "rb").read()

    def poly(points):
        pen = TTGlyphPen(None)
        pen.moveTo(points[0])
        for p in points[1:]:
            pen.lineTo(p)
        pen.closePath()
        return pen.glyph()

    order = [".notdef", "space", "A", "B"]
    fb = FontBuilder(1000, isTTF=True)
    fb.setupGlyphOrder(order)
    fb.setupCharacterMap({32: "space", 65: "A", 66: "B"})
    fb.setupGlyf({
        ".notdef": poly([(50, 0), (50, 700), (450, 700), (450, 0)]),
        "space": TTGlyphPen(None).glyph(),
        "A": poly([(50, 0), (50, 700), (550, 700), (550, 0)]),
        "B": poly([(50, 0), (300, 700), (550, 0)]),
    })
    fb.setupHorizontalMetrics({g: (600, 50) for g in order})
    fb.setupHorizontalHeader(ascent=800, descent=-200)
    fb.setupNameTable({"familyName": "Gen Boxes", "styleName": "Regular"})
    fb.setupOS2(sTypoAscender=800, sTypoDescender=-200, usWinAscent=800, usWinDescent=200)
    fb.setupPost()
    fb.save(path)
    return open(path, "rb").read()


def text_layer(font, string, size=40, pos=(10, 55), colour=(0, 0, 0)):
    return {
        "ddd": 0,
        "ind": 1,
        "ty": 5,
        "nm": "words",
        "sr": 1,
        "ks": {
            "o": static(100),
            "r": static(0),
            "p": static(list(pos) + [0]),
            "a": static([0, 0, 0]),
            "s": static([100, 100, 100]),
        },
        "ao": 0,
        "t": {
            "d": {
                "k": [
                    {
                        "s": {
                            "s": size,
                            "f": font,
                            "t": string,
                            "j": 0,
                            "tr": 0,
                            "lh": size * 1.2,
                            "ls": 0,
                            "fc": list(colour),
                        },
                        "t": 0,
                    }
                ]
            },
            "p": {},
            "m": {"g": 1, "a": {"a": 0, "k": [0, 0]}},
            "a": [],
        },
        "ip": 0,
        "op": 30,
        "st": 0,
        "bm": 0,
    }


boxes_ttf = font_boxes()
boxes_b64 = "data:font/ttf;base64," + base64.b64encode(boxes_ttf).decode()

# A text layer in a font that only has a name: no glyph outlines in the file, no font file anywhere. dotLottie's player draws it with its
# fallback font (DM Sans), and so does this module (modules/svg/lottie_fallback_font.h).
text_named = comp("text_named", 200, 80, 30, 30, [text_layer("Missing-Regular", "Hag ge 42")])
text_named["fonts"] = {"list": [{"fName": "Missing-Regular", "fFamily": "Missing", "fStyle": "Regular", "ascent": 75}]}

# The same with the font inside the file as a data URI (fPath).
text_embedded = comp("text_embedded", 200, 80, 30, 30, [text_layer("Boxes-Regular", "AB BA A")])
text_embedded["fonts"] = {
    "list": [{"fName": "Boxes-Regular", "fFamily": "Gen Boxes", "fStyle": "Regular", "fPath": boxes_b64, "ascent": 80}]
}

# And with the font file in a dotLottie (f/boxes.ttf): the animation names it as a file, and the player has to fetch it from the zip.
text_filed = comp("text_filed", 200, 80, 30, 30, [text_layer("Boxes-File", "AB BA A")])
text_filed["fonts"] = {
    "list": [{"fName": "Boxes-File", "fFamily": "Gen Boxes", "fStyle": "Regular", "fPath": "f/boxes.ttf", "ascent": 80}]
}

for name, doc in (
    ("circle", circle),
    ("loader", loader),
    ("heart", heart),
    ("tiles", tiles),
    ("text", text),
    ("text_bad_glyph", text_bad),
    ("text_named", text_named),
    ("text_embedded", text_embedded),
):
    with open(os.path.join(HERE, "samples", name + ".json"), "w") as f:
        json.dump(doc, f, separators=(",", ":"))
    print(f"samples/{name}.json")


def png(w, h, rgba):
    """A solid colour PNG, no library needed."""
    raw = b"".join(b"\x00" + bytes(rgba) * w for _ in range(h))

    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(raw))
        + chunk(b"IEND", b"")
    )


def write_zip(name, files):
    # Fixed timestamps, so a run writes the same bytes.
    with zipfile.ZipFile(os.path.join(HERE, "samples", name), "w", zipfile.ZIP_DEFLATED) as z:
        for fname, data in files:
            info = zipfile.ZipInfo(fname, (2026, 12, 13, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, data)
    print(f"samples/{name}")


# Malformed files kept as regression cases (thirdparty/thorvg/patches/0006 to 0009). No exporter writes them.
bad_easing = json.dumps(loader, separators=(",", ":"))
assert bad_easing.count('"i":{"x":[0.6]') >= 1
bad_easing = bad_easing.replace('"i":{"x":[0.6]', '"i":{"#":[0.6]', 1)

bad_precomp_shapes = json.loads(json.dumps(circle))
bad_precomp_shapes["layers"][0]["ty"] = 0

bad_glyph_code = json.loads(json.dumps(text))
del bad_glyph_code["chars"][0]["ch"]

bad_text_font = json.dumps(text_named, separators=(",", ":"))
assert bad_text_font.count('"f":"Missing-Regular"') == 1
bad_text_font = bad_text_font.replace('"f":"Missing-Regular"', '"#":"Missing-Regular"')

bad_font_name = json.dumps(text_embedded, separators=(",", ":"))
assert bad_font_name.count('"fName":"Boxes-Regular"') == 1
bad_font_name = bad_font_name.replace('"fName":"Boxes-Regular"', '"#Name":"Boxes-Regular"')

bad_font_data = json.loads(json.dumps(text_embedded))
bad_font_data["fonts"]["list"][0]["fPath"] = "data:font/ttf;base64,AAAA"


# A mask (in the layer's space, around the circle) that grows from a small square to a big one, in the old keyframe form (every keyframe holds its start "s" and its end "e").
# The last keyframe's end has no frame after it.
def mask_square(r):
    return {"i": [[0, 0]] * 4, "o": [[0, 0]] * 4, "v": [[-r, -r], [r, -r], [r, r], [-r, r]], "c": True}


bad_mask_path = json.loads(json.dumps(circle))
bad_mask_path["layers"][0]["masksProperties"] = [
    {
        "inv": False,
        "mode": "a",
        "pt": {
            "a": 1,
            "k": [
                {
                    "t": 0,
                    "s": [mask_square(20)],
                    "e": [mask_square(40)],
                    "i": {"x": [1], "y": [1]},
                    "o": {"x": [0], "y": [0]},
                },
                {"t": 30, "s": [mask_square(40)], "e": [mask_square(45)]},
            ],
        },
        "o": static(100),
        "x": static(0),
    }
]

with open(os.path.join(HERE, "samples", "bad_text_font.json"), "w") as f:
    f.write(bad_text_font + "\n")
with open(os.path.join(HERE, "samples", "bad_font_name.json"), "w") as f:
    f.write(bad_font_name + "\n")
with open(os.path.join(HERE, "samples", "bad_font_data.json"), "w") as f:
    json.dump(bad_font_data, f, separators=(",", ":"))
    f.write("\n")
with open(os.path.join(HERE, "samples", "bad_mask_path.json"), "w") as f:
    json.dump(bad_mask_path, f, separators=(",", ":"))
    f.write("\n")
with open(os.path.join(HERE, "samples", "bad_glyph_code.json"), "w") as f:
    json.dump(bad_glyph_code, f, separators=(",", ":"))
    f.write("\n")
with open(os.path.join(HERE, "samples", "bad_easing.json"), "w") as f:
    f.write(bad_easing + "\n")
with open(os.path.join(HERE, "samples", "bad_precomp_shapes.json"), "w") as f:
    json.dump(bad_precomp_shapes, f, separators=(",", ":"))
    f.write("\n")
print("samples/bad_*.json")

write_zip(
    "circle.lottie",
    [
        (
            "manifest.json",
            json.dumps({"version": "1", "generator": "gen_samples.py", "animations": [{"id": "circle"}]}),
        ),
        ("animations/circle.json", json.dumps(circle, separators=(",", ":"))),
    ],
)

picture = {
    "v": "5.7.0",
    "fr": 30,
    "ip": 0,
    "op": 30,
    "w": 40,
    "h": 40,
    "nm": "image",
    "ddd": 0,
    "assets": [{"id": "img_0", "w": 20, "h": 20, "u": "/images/", "p": "green.png", "e": 0}],
    "layers": [
        {
            "ddd": 0,
            "ind": 1,
            "ty": 2,
            "nm": "picture",
            "refId": "img_0",
            "sr": 1,
            "ks": {
                "o": static(100),
                "r": static(0),
                "p": static([20, 20, 0]),
                "a": static([10, 10, 0]),
                "s": static([100, 100, 100]),
            },
            "ao": 0,
            "ip": 0,
            "op": 30,
            "st": 0,
            "bm": 0,
        }
    ],
}
write_zip(
    "image.lottie",
    [
        ("manifest.json", json.dumps({"version": "2", "animations": [{"id": "picture"}]})),
        ("a/picture.json", json.dumps(picture, separators=(",", ":"))),
        ("i/green.png", png(20, 20, (0, 200, 0, 255))),
    ],
)

# A still circle whose fill colour ("dot_color") and opacity ("dot_opacity") are Lottie slots, for the dotLottie themes.
themed_fill = fill((1, 0, 0))
themed_fill["c"]["sid"] = "dot_color"
themed_fill["o"]["sid"] = "dot_opacity"
themed = comp(
    "themed",
    100,
    100,
    30,
    60,
    [layer(1, "dot", [group([ellipse(60, 60, (50, 50)), themed_fill, transform()])])],
)
themed["slots"] = {"dot_color": {"p": static([1, 0, 0, 1])}, "dot_opacity": {"p": static(100)}}
write_zip(
    "themed.lottie",
    [
        (
            "manifest.json",
            json.dumps({
                "version": "2",
                "animations": [{"id": "themed", "autoplay": True, "loop": True, "speed": 2, "initialTheme": "green"}],
                "themes": [
                    {"id": "green"},
                    {"id": "blue", "animations": ["themed"]},
                    {"id": "elsewhere", "animations": ["other"]},
                ],
                "stateMachines": [{"id": "idle"}],
            }),
        ),
        ("a/themed.json", json.dumps(themed, separators=(",", ":"))),
        ("t/green.json", json.dumps({"rules": [{"id": "dot_color", "type": "Color", "value": [0, 1, 0]}]})),
        (
            "t/blue.json",
            json.dumps({
                "rules": [
                    {"id": "dot_color", "type": "Color", "value": [0, 0, 1]},
                    {"id": "dot_opacity", "type": "Scalar", "value": 50},
                    {"id": "no_such_slot", "type": "Scalar", "value": 1},
                ]
            }),
        ),
        ("t/elsewhere.json", json.dumps({"rules": [{"id": "dot_color", "type": "Color", "value": [1, 1, 0]}]})),
        ("s/idle.json", json.dumps({"initial": "a", "states": [{"name": "a", "type": "PlaybackState"}]})),
    ],
)


# ---- A dotLottie with a state machine (tests/lottie/state_machine_reference.mjs plays it in dotlottie-web, test_html_ui_lottie_state_machine.h
# plays the same scenarios here). 100x100, 60 fps, 60 frames: markers a, b and c are thirds of a second; "button" is a 40x40 square at
# (10,10) to (50,50) the pointer interactions test, "dot" slides along the bottom.
def rect(w, h, p=(0, 0)):
    return {"ty": "rc", "d": 1, "s": static([w, h]), "p": static(list(p)), "r": static(0), "nm": "Rect"}


sm_animation = comp(
    "sm",
    100,
    100,
    60,
    60,
    [
        # blue while a plays, turning orange through b and green through c, so a look shows which state is playing
        layer(
            1,
            "button",
            [
                group([
                    rect(40, 40, (30, 30)),
                    fill(kf([(0, [0, 0.4, 1, 1]), (20, [0, 0.4, 1, 1]), (40, [1, 0.5, 0, 1]), (60, [0, 0.8, 0.3, 1])])),
                    transform(),
                ])
            ],
        ),
        layer(
            2,
            "dot",
            [group([ellipse(16, 16), fill((1, 0.3, 0)), transform()])],
            p=kf_pos([(0, [20, 80, 0]), (60, [80, 80, 0])]),
        ),
    ],
    markers=[("a", 0, 20), ("b", 20, 20), ("c", 40, 20)],
)


def playback(name, transitions, segment="", **fields):
    state = {"type": "PlaybackState", "name": name, "animation": "", "transitions": transitions}
    if segment:
        state["segment"] = segment
    state.update(fields)
    return state


def go(to, *guards, **extra):
    t = {"type": "Transition", "toState": to}
    if guards:
        t["guards"] = list(guards)
    t.update(extra)
    return t


def tweened(to, duration, easing, *guards):
    t = {"type": "Tweened", "toState": to, "duration": duration, "easing": easing}
    if guards:
        t["guards"] = list(guards)
    return t


def guard_bool(name, value):
    return {"type": "Boolean", "inputName": name, "conditionType": "Equal", "compareTo": value}


def guard_num(name, condition, value):
    return {"type": "Numeric", "inputName": name, "conditionType": condition, "compareTo": value}


def guard_str(name, value):
    return {"type": "String", "inputName": name, "conditionType": "Equal", "compareTo": value}


def guard_event(name):
    return {"type": "Event", "inputName": name}


sm_demo = {
    "initial": "start",
    "inputs": [
        {"type": "Numeric", "name": "count", "value": 0},
        {"type": "Boolean", "name": "on", "value": False},
        {"type": "String", "name": "mode", "value": "idle"},
        {"type": "Event", "name": "go"},
        {"type": "Event", "name": "reset"},
    ],
    "states": [
        playback(
            "start",
            [
                go("active", guard_bool("on", True)),
                go("counted", guard_num("count", "GreaterThanOrEqual", 3)),
                tweened("tweened", 0.2, [0.4, 0, 0.2, 1], guard_event("go")),
            ],
            segment="a",
            loop=True,
            autoplay=True,
        ),
        playback(
            "active",
            [go("start", guard_bool("on", False))],
            segment="b",
            loop=False,
            autoplay=True,
            speed=2,
            entryActions=[{"type": "SetString", "inputName": "mode", "value": "active"}],
            exitActions=[{"type": "SetString", "inputName": "mode", "value": "idle"}],
        ),
        playback("counted", [], segment="c", loop=False, autoplay=True, speed=4, final=True),
        playback("tweened", [go("start", guard_str("mode", "back"))], segment="c", loop=True, autoplay=True),
        {"type": "GlobalState", "name": "global", "transitions": [go("start", guard_event("reset"))]},
    ],
    "interactions": [
        {"type": "Click", "layerName": "button", "actions": [{"type": "Toggle", "inputName": "on"}]},
        {
            "type": "PointerDown",
            "layerName": "button",
            "actions": [{"type": "Increment", "inputName": "count", "value": 1}],
        },
        {
            "type": "PointerEnter",
            "layerName": "button",
            "actions": [{"type": "SetString", "inputName": "mode", "value": "hover"}],
        },
        {
            "type": "PointerExit",
            "layerName": "button",
            "actions": [{"type": "SetString", "inputName": "mode", "value": "idle"}],
        },
        {
            "type": "OnComplete",
            "stateName": "active",
            "actions": [{"type": "SetBoolean", "inputName": "on", "value": False}],
        },
        {"type": "OnLoopComplete", "stateName": "start", "actions": [{"type": "FireCustomEvent", "value": "looped"}]},
    ],
}

write_zip(
    "statemachine.lottie",
    [
        (
            "manifest.json",
            json.dumps({
                "version": "2",
                "animations": [{"id": "sm", "autoplay": False, "loop": False}],
                "stateMachines": [{"id": "demo"}],
            }),
        ),
        ("a/sm.json", json.dumps(sm_animation, separators=(",", ":"))),
        ("s/demo.json", json.dumps(sm_demo, indent=1)),
    ],
)

# ---- A dotLottie for the state machine parts that change the picture itself (tests/lottie/state_machine_extras_*): a state's
# backgroundColor, the SetTheme action and OpenUrl. 100x100, one still frame. "swatch" is a 20x20 square at (70,10) to (90,30) whose
# colour is the slot "swatch_color" (grey); the themes "red" and "blue" colour it. "blob" is a green triangle whose path is the slot
# "blob_path"; the theme "red" replaces it with a square (a BezierPath rule), "blue" leaves it.
ex_swatch = fill((0.5, 0.5, 0.5))
ex_swatch["c"]["sid"] = "swatch_color"
ex_triangle = {
    "ty": "sh",
    "ks": {
        "a": 0,
        "k": {"i": [[0, 0]] * 3, "o": [[0, 0]] * 3, "v": [[60, 60], [90, 60], [75, 90]], "c": True},
        "sid": "blob_path",
    },
    "nm": "Path",
}
ex_animation = comp(
    "ex",
    100,
    100,
    30,
    30,
    [
        layer(1, "swatch", [group([rect(20, 20, (80, 20)), ex_swatch, transform()])]),
        layer(2, "blob", [group([ex_triangle, fill((0, 1, 0)), transform()])]),
    ],
)
ex_animation["slots"] = {
    "swatch_color": {"p": static([0.5, 0.5, 0.5, 1])},
    "blob_path": {
        "p": {"a": 0, "k": {"i": [[0, 0]] * 3, "o": [[0, 0]] * 3, "v": [[60, 60], [90, 60], [75, 90]], "c": True}}
    },
}


def bg(r, g, b, a):
    return (r << 24) | (g << 16) | (b << 8) | a


ex_machine = {
    "initial": "plain",
    "inputs": [
        {"type": "String", "name": "theme", "value": "blue"},
        {"type": "String", "name": "link", "value": "https://example.com/linked"},
        {"type": "Event", "name": "to_bg"},
        {"type": "Event", "name": "to_theme"},
        {"type": "Event", "name": "to_dynamic"},
        {"type": "Event", "name": "to_missing"},
        {"type": "Event", "name": "back"},
    ],
    "states": [
        playback(
            "plain",
            [
                go("bg", guard_event("to_bg")),
                go("themed", guard_event("to_theme")),
                go("dynamic", guard_event("to_dynamic")),
                go("missing", guard_event("to_missing")),
            ],
        ),
        playback("bg", [go("plain", guard_event("back"))], backgroundColor=bg(255, 204, 0, 255)),
        playback(
            "themed",
            [go("plain", guard_event("back"))],
            backgroundColor=bg(51, 102, 204, 128),
            entryActions=[{"type": "SetTheme", "value": "red"}],
        ),
        playback("dynamic", [go("plain", guard_event("back"))], entryActions=[{"type": "SetTheme", "value": "$theme"}]),
        playback("missing", [go("plain", guard_event("back"))], entryActions=[{"type": "SetTheme", "value": "nope"}]),
    ],
    "interactions": [
        {"type": "PointerDown", "actions": [{"type": "OpenUrl", "url": "https://example.com/a", "target": "_self"}]},
        {
            "type": "PointerUp",
            "actions": [{"type": "OpenUrl", "url": "https://blocked.example.org/b", "target": "_blank"}],
        },
        {"type": "Click", "actions": [{"type": "OpenUrl", "url": "$link", "target": ""}]},
    ],
}

write_zip(
    "statemachine_extras.lottie",
    [
        (
            "manifest.json",
            json.dumps({
                "version": "2",
                "animations": [{"id": "ex", "autoplay": False, "loop": False}],
                "themes": [{"id": "red"}, {"id": "blue"}],
                "stateMachines": [{"id": "extras"}],
            }),
        ),
        ("a/ex.json", json.dumps(ex_animation, separators=(",", ":"))),
        (
            "t/red.json",
            json.dumps({
                "rules": [
                    {"id": "swatch_color", "type": "Color", "value": [1, 0, 0]},
                    {
                        "id": "blob_path",
                        "type": "BezierPath",
                        "value": {"vertices": [[10, 60], [50, 60], [50, 90], [10, 90]], "closed": True},
                    },
                ]
            }),
        ),
        ("t/blue.json", json.dumps({"rules": [{"id": "swatch_color", "type": "Color", "value": [0, 0, 1]}]})),
        ("s/extras.json", json.dumps(ex_machine, indent=1)),
    ],
)

write_zip(
    "font_file.lottie",
    [
        (
            "manifest.json",
            json.dumps({"version": "2", "animations": [{"id": "text_filed", "autoplay": False, "loop": False}]}),
        ),
        ("a/text_filed.json", json.dumps(text_filed, separators=(",", ":"))),
        ("f/boxes.ttf", boxes_ttf),
    ],
)
