# Checks frame_costs' counts per frame against what task 841 left: python3 check.py <prefix>.json
import json
import sys

d = json.load(open(sys.argv[1]))
n = d["perFrame"]
failed = False
# The limit of each count. The fixture has 40 meshes, drawn in several passes, and one 3D viewport with glow. In brackets,
# what a template from before task 841 sends.
LIMITS = {
    "bindBuffer(element)": 8,  # (242) a vertex array keeps its element buffer
    "createFramebuffer": 0,  # (2) the back buffer blur and the SDF pass
    "deleteFramebuffer": 0,  # (2)
    "texParameteri": 40,  # (48) the area light tables
    "bufferData(uniform)": 9,  # (10) the tone map block
    "useProgram(0)": 2,  # (4) after glow and the post copy
    "bindVertexArray": 280,  # (295) glow's passes
}
for name, limit in LIMITS.items():
    value = n.get(name, 0)
    ok = value <= limit
    failed |= not ok
    print(f"{'ok  ' if ok else 'FAIL'} {name}: {value} a frame (at most {limit})")
errors = [line for line in d["logs"] if "error" in line.lower()]
if errors:
    failed = True
    print("FAIL console errors:", errors[:5])
sys.exit(1 if failed or d["frames"] < 10 else 0)
