# Writes scene.json: the two-room GI test scene, shared by Godot, Blender (truth) and Unreal.
# Godot coordinates (metres, Y up). Colours are linear.
import json
import os
from typing import Any

W = [0.725, 0.725, 0.725]
RED = [0.63, 0.065, 0.05]
GRN = [0.14, 0.45, 0.091]
FLOOR = [0.5, 0.5, 0.5]
GREY = [0.6, 0.6, 0.6]
T = 0.2
boxes: list[dict[str, Any]] = []


def box(name, mn, mx, col, rot_y=0.0):
    c = [(mn[i] + mx[i]) / 2 for i in range(3)]
    s = [mx[i] - mn[i] for i in range(3)]
    boxes.append({"name": name, "center": c, "size": s, "color": col, "rot_y": rot_y})


# Room A: x -3..3, y 0..3, z -2..2. Room B: x -7.2..-3.2. Wall between at x -3.2..-3.
box("floor", [-7.4, -T, -2.2], [3.2, 0, 2.2], FLOOR)
box("ceiling", [-7.4, 3, -2.2], [3.2, 3 + T, 2.2], W)
box("wall_red", [-3.0, 0, -2.2], [3.2, 3, -2.0], RED)  # room A, -z
box("wall_green", [-3.0, 0, 2.0], [3.2, 3, 2.2], GRN)  # room A, +z
box("wallB_nz", [-7.4, 0, -2.2], [-3.0, 3, -2.0], W)
box("wallB_pz", [-7.4, 0, 2.0], [-3.0, 3, 2.2], W)
box("wallB_end", [-7.4, 0, -2.0], [-7.2, 3, 2.0], W)
# +x wall with a window z -1..1, y 1..2.5
box("win_below", [3.0, 0, -2.0], [3.2, 1.0, 2.0], W)
box("win_above", [3.0, 2.5, -2.0], [3.2, 3.0, 2.0], W)
box("win_left", [3.0, 1.0, -2.0], [3.2, 2.5, -1.0], W)
box("win_right", [3.0, 1.0, 1.0], [3.2, 2.5, 2.0], W)
# dividing wall with a door z -0.5..0.5, y 0..2.1
box("door_left", [-3.2, 0, -2.0], [-3.0, 3, -0.5], W)
box("door_right", [-3.2, 0, 0.5], [-3.0, 3, 2.0], W)
box("door_above", [-3.2, 2.1, -0.5], [-3.0, 3, 0.5], W)
# props in room A
box("crate", [-1.4, 0, -1.3], [-0.6, 0.8, -0.5], GREY, 20.0)
box("table_top", [-2.4, 0.72, 0.6], [-1.2, 0.78, 1.4], W)
for i, (x, z) in enumerate([(-2.35, 0.65), (-1.25, 0.65), (-2.35, 1.35), (-1.25, 1.35)]):
    box(f"table_leg{i}", [x - 0.03, 0, z - 0.03], [x + 0.03, 0.72, z + 0.03], W)
# a block in room B
box("blockB", [-6.4, 0, -1.6], [-5.6, 1.0, -0.8], GREY)
spheres = [
    {"name": "ball", "center": [0.2, 0.4, -1.2], "radius": 0.4, "color": GREY},
    {"name": "head_red", "center": [-0.2, 1.6, -1.5], "radius": 0.12, "color": GREY},  # near the red wall, in shade
    {"name": "head_mid", "center": [-1.8, 1.6, 0.0], "radius": 0.12, "color": GREY},  # middle of room A, in shade
    {"name": "head_b", "center": [-5.2, 1.6, 0.6], "radius": 0.12, "color": GREY},  # room B
]
CAMS: list[dict[str, Any]] = [
    {"name": "a_patch", "eye": [2.4, 1.6, 1.6], "at": [-2.5, 0.9, -0.9]},  # sun patch in view
    {"name": "a_away", "eye": [-0.2, 1.6, 0.3], "at": [-3.1, 1.3, -0.2]},  # sun patch behind the camera, door in view
    {"name": "b_in", "eye": [-3.5, 1.6, 0.0], "at": [-7.2, 1.2, -0.3]},  # inside room B, light source behind
]
scene: dict[str, Any] = {
    "boxes": boxes,
    "spheres": spheres,
    "sun": {"dir_to_light": [1.0, 1.0, -0.3], "color": [1.0, 0.95, 0.85], "energy": 3.0},
    "sky": {"color": [0.55, 0.7, 1.0], "energy": 1.0},
    "res": [1280, 720],
    "vfov": 60.0,
    "cams": CAMS,
}
# The reflection check: a small mirror square to the a_away view, 0.3 m in front of its eye, seen from as far on the other
# side. What the mirror shows is the a_away picture flipped left to right, so that picture's truth judges it, and every
# surface in it is behind the camera. Only the rtrefl variant has the mirror in the scene.
away = CAMS[1]
f = [away["at"][i] - away["eye"][i] for i in range(3)]
length = sum(v * v for v in f) ** 0.5
f = [v / length for v in f]
D = 0.3
eye = [away["eye"][i] + 2 * D * f[i] for i in range(3)]
scene["mirror"] = {
    "center": [away["eye"][i] + D * f[i] for i in range(3)],
    "normal": f,
    "size": [0.5, 0.3],
    "eye": eye,
    "at": [eye[i] - f[i] for i in range(3)],
}
with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "project", "scene.json"), "w") as out:
    json.dump(scene, out, indent=1)
    out.write("\n")
print(len(boxes), "boxes")
