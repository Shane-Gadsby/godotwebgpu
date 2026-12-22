#!/usr/bin/env python3
"""check.py <prefix> [--max-boot-reads N]: reads run.mjs's <prefix>.png and .json and checks what the deferred compile must keep:
every program that is used draws (green, red, yellow canvas rects, the blue spatial quad), the corrupted one gives an error in the
console at its first draw and leaves a hole (the quad shows through), nothing else is wrong. With --max-boot-reads N it also checks that
at most N shader or program status reads were made before the main scene's _ready (the stall this task removes)."""

import json
import sys

from PIL import Image

prefix = sys.argv[1]
max_reads = int(sys.argv[sys.argv.index("--max-boot-reads") + 1]) if "--max-boot-reads" in sys.argv else None
info = json.load(open(prefix + ".json"))
im = Image.open(prefix + ".png").convert("RGB")
cx, cy, cw, ch = info["canvas"]
scale = cw / 320.0


def px(x, y):
    return im.getpixel((int(cx + x * scale), int(cy + y * scale)))


expect = {
    "default canvas shader (green)": ((40, 30), (0, 255, 0)),
    "canvas shader (red)": ((120, 30), (255, 0, 0)),
    "corrupted canvas shader leaves a hole, the 3D quad shows (blue)": ((200, 30), (0, 0, 255)),
    "canvas shader (yellow)": ((280, 30), (255, 255, 0)),
    "spatial shader (blue)": ((160, 120), (0, 0, 255)),
}
bad = 0
for name, ((x, y), want) in expect.items():
    got = px(x, y)
    ok = max(abs(a - b) for a, b in zip(got, want)) <= 6
    print(("ok   " if ok else "FAIL ") + name, got, "want", want)
    bad += not ok
logs = info["logs"]
errs = [line for line in logs if "shader compilation failed" in line or "Program linking failed" in line]
print(("ok   " if errs else "FAIL ") + f"the corrupted shader's error reached the console ({len(errs)} lines)")
bad += not errs
errs_other = [line for line in logs if line.startswith("PAGEERROR") or "Uncaught" in line]
print(("ok   " if not errs_other else "FAIL ") + "no page errors", errs_other[:2])
bad += bool(errs_other)
st = info["st"]
print(
    f"status reads before the main scene's _ready: {st['atReady'][0]} ({st['atReady'][1]:.1f} ms), in all {st['all'][0]} ({st['all'][1]:.1f} ms)"
)
if max_reads is not None:
    ok = 0 <= st["atReady"][0] <= max_reads
    print(("ok   " if ok else "FAIL ") + f"at most {max_reads} status reads before _ready")
    bad += not ok
sys.exit(1 if bad else 0)
