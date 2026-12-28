"""Writes dof.json, mb.json and shots.json: one description both engines build. Godot coordinates, metres."""

import json
import math
import sys

D = sys.argv[1]


def obj(mesh, mat, pos, size, rz=0.0, group=""):
    c, s = math.cos(math.radians(rz)), math.sin(math.radians(rz))
    return {
        "mesh": mesh,
        "mat": mat,
        "pos": pos,
        "group": group,
        "basis": [[c * size[0], s * size[0], 0], [-s * size[1], c * size[1], 0], [0, 0, size[2]]],
    }


# Unlit colours, linear.
MATS = {
    "tile_a": [0.20, 0.22, 0.26],
    "tile_b": [0.07, 0.08, 0.10],
    "white": [0.75, 0.75, 0.72],
    "black": [0.01, 0.01, 0.01],
    "red": [0.55, 0.04, 0.03],
    "green": [0.05, 0.45, 0.10],
    "blue": [0.04, 0.10, 0.55],
    "orange": [0.8, 0.30, 0.02],
    "yellow": [0.75, 0.60, 0.05],
    "wall": [0.28, 0.25, 0.20],
    "lamp_w": [30, 30, 30],
    "lamp_o": [30, 13, 3],
    "lamp_b": [4, 10, 30],
    "lamp_hot": [200, 160, 100],
}
# ---- depth of field: camera at the origin looking down -Z, focus at 2 m.
o = []
FOCUS = 2.0


def at(px, py, d, vfov=2 * math.degrees(math.atan(12 / 50))):
    """World position that lands on pixel (px, py) of 1920x1080 at distance d."""
    f = 540 / math.tan(math.radians(vfov) / 2)
    return [(px - 960) / f * d, -(py - 540) / f * d, -d]


def span(px, d):
    return px / (540 / math.tan(math.atan(12 / 50))) * d


for iy in range(18):
    for ix in range(32):
        o.append(
            obj(
                "cube",
                "tile_a" if (ix + iy) % 2 else "tile_b",
                at(ix * 80 - 240, iy * 80 - 140, 30),
                [span(80, 30), span(80, 30), 0.01],
            )
        )
# A row of small bright lamps far away, a second row nearer and dimmer in size, and lamps to the corners.
for i, px in enumerate(range(160, 1800, 165)):
    o.append(obj("sphere", ["lamp_w", "lamp_o", "lamp_b"][i % 3], at(px, 190, 10), [span(5, 10)] * 3))
for i, px in enumerate(range(200, 1800, 230)):
    o.append(obj("sphere", "lamp_hot", at(px, 340, 10), [span(3, 10)] * 3))
for px, py in [(70, 70), (1850, 70), (70, 1010), (1850, 1010), (70, 540), (1850, 540)]:
    o.append(obj("sphere", "lamp_w", at(px, py, 10), [span(5, 10)] * 3))
# In focus: a resolution card and a ball, in front of the far background.
for i in range(12):
    o.append(
        obj(
            "cube",
            "white" if i % 2 else "black",
            at(770 + i * 22, 640, FOCUS),
            [span(22, FOCUS), span(300, FOCUS), 0.002],
        )
    )
o.append(obj("sphere", "orange", at(1220, 640, FOCUS), [span(260, FOCUS)] * 3))
# Foreground: a dark post over the focused card, a bright bar across the lamps' edge, and a ball at the right edge.
o.append(obj("cube", "black", at(850, 760, 0.9), [span(55, 0.9), span(640, 0.9), 0.002]))
o.append(obj("cube", "green", at(420, 700, 0.9), [span(50, 0.9), span(620, 0.9), 0.002], 18))
o.append(obj("sphere", "red", at(1650, 820, 0.9), [span(240, 0.9)] * 3))
o.append(obj("cube", "white", at(1150, 930, 0.9), [span(700, 0.9), span(14, 0.9), 0.002], 6))
# A thin in-focus rail that runs under the foreground.
o.append(obj("cube", "yellow", at(960, 860, FOCUS), [span(1100, FOCUS), span(10, FOCUS), 0.002]))
json.dump({"objects": o, "mats": MATS}, open(D + "/dof.json", "w"))

# ---- motion blur: a fan in front of a patterned wall; posts and dots for the pan.
o = []
for iy in range(10):
    for ix in range(-30, 31):
        o.append(
            obj(
                "cube",
                "tile_a" if (ix + iy) % 2 else "wall",
                [ix * 0.45, (iy - 5) * 0.45 + 0.2, -8],
                [0.45, 0.45, 0.01],
            )
        )
for ix in range(-14, 15):
    o.append(obj("cube", "white" if ix % 2 else "blue", [ix * 0.62 + 0.3, -0.35, -5], [0.05, 2.0, 0.05]))
    o.append(obj("sphere", "lamp_o" if ix % 3 == 0 else "white", [ix * 0.55, 0.95, -5], [0.05] * 3))
FAN = [-0.25, 0.05, -4.0]
for i in range(5):
    a = i * 72.0
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    o.append(
        obj(
            "cube",
            ["white", "orange", "white", "green", "white"][i],
            [FAN[0] + c * 0.42, FAN[1] + s * 0.42, FAN[2]],
            [0.66, 0.14, 0.02],
            a,
            "fan",
        )
    )
    o.append(obj("cube", "red", [FAN[0] + c * 0.73, FAN[1] + s * 0.73, FAN[2] + 0.02], [0.03, 0.14, 0.02], a, "fan"))
o.append(obj("sphere", "black", [FAN[0], FAN[1], FAN[2] + 0.03], [0.2] * 3))
json.dump({"objects": o, "mats": MATS}, open(D + "/mb.json", "w"))


# ---- shots: per frame camera [x, y, z, pitch, yaw] (degrees, Godot), group motion.
def look(frm, to):
    dx, dy, dz = (to[i] - frm[i] for i in range(3))
    return [*frm, math.degrees(math.atan2(dy, math.hypot(dx, dz))), math.degrees(math.atan2(-dx, -dz))]


T = [20, 0, 0]
cam = look([20, 1.25, 5.0], [20, 1.0, 0])
dist = math.dist([0, 1.25, 5.0], [0, 1.0, 0])
tan20 = math.tan(math.radians(20))
px = 2 * dist * tan20 / 1080
pole_step = 8.0 * 2 * 3 * tan20 / 1080


def panned(f):  # base camera moved along its right axis by f frames of 2.3 px
    return [cam[0] + 2.3 * px * f, *cam[1:]]


def pole(f):
    return [20 - 1.2 + pole_step * f, 1.3, 2.0]


PARKED = [20, -20, 2.0]
# Frames: 0-47 settle, 48-52 still; 53-96 pan f=0..43; 97-136 still; 137-180 pole f=0..43.
aa = {
    "cam": [cam] * 53 + [panned(f) for f in range(44)] + [cam] * 84,
    "pole": [PARKED] * 137 + [pole(f) for f in range(44)],
}
# Reference: 0 still, 1-4 pan f=40..43, 5-8 pole f=40..43.
ref = {
    "cam": [cam] + [panned(f) for f in range(40, 44)] + [cam] * 4,
    "pole": [PARKED] * 5 + [pole(f) for f in range(40, 44)],
}
dofcam = {"cam": [[0, 0, 0, 0, 0]] * 3}
N = 60
fan = {"cam": [[0, 0, 0, 0, 0]] * N, "spin": [f * 8.0 for f in range(N)]}
pan = {"cam": [[0, 0, 0, 0, 30.0 - f * 1.0] for f in range(N)], "spin": [0.0] * N}
json.dump(
    {"aa": aa, "aaref": ref, "dof": dofcam, "fan": fan, "pan": pan, "fan_centre": FAN}, open(D + "/shots.json", "w")
)
