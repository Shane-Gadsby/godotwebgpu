#!/usr/bin/env python3
"""Writes the rounded box edge fixtures (task 340): circles 10-200 px, radii 2-40 px, elliptical and per-corner radii, borders on and
off, one and several background layers, on light and dark backdrops, at fractional positions and sizes. Chrome 159 is the reference
(pixel run); edge_stats.py says whether HtmlView's edge is heavier or lighter than Skia's, and by how much."""

import os

HERE = os.path.dirname(os.path.abspath(__file__))


def write(name, body, backdrop="#fff"):
    head = f"<!doctype html><html><head><style>body{{margin:0;background:{backdrop}}}div{{position:absolute}}</style></head><body>\n"
    with open(os.path.join(HERE, "fixtures", name + ".html"), "w") as f:
        f.write(head + "\n".join(body) + "\n</body></html>\n")


def box(x, y, w, h, style):
    return f'<div style="left:{x}px;top:{y}px;width:{w}px;height:{h}px;{style}"></div>'


# Circles of every size, a solid colour.
def circles(name, colour, backdrop):
    d = []
    x = 8
    for s in (10, 16, 24, 32, 48, 64):
        d.append(box(x, 8, s, s, f"border-radius:50%;background:{colour}"))
        x += s + 10
    x, y = 8, 90
    for s in (90, 110, 150):
        d.append(box(x, y, s, s, f"border-radius:{s // 2}px;background:{colour}"))
        x += s + 10
    # Not whole sizes: fractional lefts, tops and sizes.
    for i, s in enumerate((13.5, 21.25, 37.6)):
        d.append(box(8.4 + i * 60.3, 250.7, s, s, f"border-radius:50%;background:{colour}"))
    write(name, d, backdrop)


circles("rounded_circles", "#e53935", "#fff")
circles("rounded_circles_dark", "#ffb300", "#202428")
write("rounded_circle_200", [box(50, 50, 200, 200, "border-radius:100px;background:#1e88e5")])

# Radii 2..40 on rectangles, then elliptical and per-corner ones.
d = []
x, y = 8, 8
for r in (2, 4, 6, 8, 10, 12, 16, 20, 24, 30, 40):
    d.append(box(x, y, 56, 40, f"border-radius:{r}px;background:#43a047"))
    x += 64
    if x > 340:
        x, y = 8, y + 52
y = 116
x = 8
n = 0
for rr in (
    "30px/10px",
    "10px/20px",
    "50%/30%",
    "20px 4px",
    "4px 20px 12px 0",
    "30px 0 30px 0",
    "100% 0 0 0",
    "5px 10px 15px 20px / 20px 15px 10px 5px",
):
    d.append(box(x, y, 70, 46, f"border-radius:{rr};background:#8e24aa"))
    x += 80
    n += 1
    if n % 5 == 0:
        x, y = 8, y + 58
write("rounded_radii", d)

# Borders on and off.
d = []
x, y = 8, 8
for bw, r in ((1, 8), (1, 20), (2, 12), (2, 30), (3, 16), (4, 20), (6, 24), (8, 30), (12, 40), (4, 4)):
    d.append(
        box(x, y, 60, 60, f"border-radius:{r}px;background:#fdd835;border:{bw}px solid #3949ab;box-sizing:border-box")
    )
    x += 76
    if x > 340:
        x, y = 8, y + 76
# Border only, a ring, and a border of one colour over a translucent fill.
d.append(box(8, 164, 60, 60, "border-radius:50%;border:5px solid #d81b60;box-sizing:border-box"))
d.append(
    box(
        84,
        164,
        60,
        60,
        "border-radius:50%;border:2px solid #00897b;background:rgba(0,137,123,.35);box-sizing:border-box",
    )
)
d.append(
    box(160, 164, 90, 60, "border-radius:30px/20px;border:3px solid #6d4c41;background:#ffe0b2;box-sizing:border-box")
)
d.append(
    box(
        266,
        164,
        60,
        60,
        "border-radius:10px;border-left:6px solid #e53935;border-top:2px solid #43a047;border-right:4px solid #1e88e5;border-bottom:1px solid #000;background:#eee;box-sizing:border-box",
    )
)
write("rounded_border", d)

# One and several background layers.
d = []
lay = [
    "background:#e53935",
    "background:#e53935 linear-gradient(90deg,#1e88e5,#fdd835)",
    "background:linear-gradient(135deg,#1e88e5,#fdd835)",
    "background:linear-gradient(#f0a,#0af),linear-gradient(90deg,rgba(255,255,255,.5),rgba(0,0,0,.5))",
    "background:radial-gradient(circle at 30% 30%,#fff,#3949ab)",
    "background:#ffeb3b linear-gradient(90deg,transparent 40%,#e53935 40%) no-repeat",
    "background:#263238 linear-gradient(#80cbc4,#80cbc4) 6px 6px/40px 40px no-repeat",
    "background:conic-gradient(#e53935,#fdd835,#43a047,#1e88e5,#e53935)",
]
x, y = 8, 8
for i, s in enumerate(lay):
    rad = "50%" if i % 2 == 0 else "16px"
    d.append(box(x, y, 90, 90, f"border-radius:{rad};{s}"))
    x += 98
    if x > 320:
        x, y = 8, y + 98
d.append(
    box(
        8,
        210,
        90,
        80,
        "border-radius:20px;border:3px solid #000;background:#e53935 linear-gradient(90deg,#1e88e5,#fdd835);box-sizing:border-box",
    )
)
d.append(
    box(
        106,
        210,
        90,
        80,
        "border-radius:40px;border:6px solid rgba(0,0,0,.4);background:#e53935 linear-gradient(90deg,#1e88e5,#fdd835);box-sizing:border-box",
    )
)
write("rounded_layers", d)

# The same, on a dark backdrop.
d = []
x, y = 8, 8
for i, s in enumerate(lay[:6]):
    rad = "50%" if i % 2 == 0 else "16px"
    d.append(box(x, y, 90, 90, f"border-radius:{rad};{s}"))
    x += 98
    if x > 320:
        x, y = 8, y + 98
d.append(box(8, 210, 90, 80, "border-radius:20px;border:3px solid #cfd8dc;background:#455a64;box-sizing:border-box"))
write("rounded_layers_dark", d, "#101418")

# Fractional positions and sizes.
d = []
for i in range(12):
    fx = i * 0.125
    d.append(
        box(
            10 + (i % 4) * 96 + fx,
            10 + (i // 4) * 90 + fx * 0.7,
            80.5 + fx,
            70.3 + fx * 0.3,
            f"border-radius:{6 + i * 3}px;background:#00acc1",
        )
    )
d.append(box(10.5, 280.25, 300.75, 10.5, "border-radius:5.25px;background:#00acc1"))
write("rounded_fractional", d)
