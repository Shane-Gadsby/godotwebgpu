#!/usr/bin/env bash
# Lights, decals, reflection probes and fog that appear in a scene that had none still draw (board task 1232).
#
#   webgpu_tests/late_features/run.sh
#
# The colour pass compiles their code out while a view has none. The scene starts bare and shows one thing at a time, natively on Vulkan
# and in real-GPU Chrome, both under Xvfb. Each must change its own part of the picture, and only that (fog: all of it), and go away again.
# Also checks the hold: omni code stays compiled in for 120 frames after the last omni light leaves the view, then goes.
# Environment: EDITOR_BIN, TEMPLATE (default this tree's build; its shader toolchain must be the editor's), KEEP=1 keeps the scratch folder.
# Exit: 0 pass, 1 fail, 2 skip (no xvfb-run). Takes about half a minute.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.dlink.zip}"
command -v xvfb-run > /dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
[[ -x "$EDITOR" ]] || { echo "FAIL -- no editor at $EDITOR"; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "FAIL -- no web template at $TEMPLATE"; exit 1; }

WORK="$(mktemp -d)"
if [[ "${KEEP:-0}" == 1 ]]; then echo "scratch: $WORK"; else trap 'rm -rf "$WORK"' EXIT; fi
cp -r "$HERE/godot" "$WORK/project"
mkdir -p "$WORK/export" "$WORK/web" "$WORK/native"
cat > "$WORK/project/export_presets.cfg" << PRESET
[preset.0]

name="WebGPU"
platform="Web"
runnable=true
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path="$WORK/export/index.html"
script_export_mode=1

[preset.0.options]

custom_template/debug=""
custom_template/release="$TEMPLATE"
variant/extensions_support=false
variant/thread_support=false
html/export_icon=false
PRESET

"$EDITOR" --headless --path "$WORK/project" --import > /dev/null 2>&1 || true
timeout 120 xvfb-run -a -s "-screen 0 1280x800x24" "$EDITOR" --rendering-driver vulkan --path "$WORK/project" -- "$WORK/native" > "$WORK/native.log" 2>&1 &
NATIVE=$!
timeout 600 xvfb-run -a -s "-screen 0 1600x900x24" "$EDITOR" --rendering-driver vulkan --path "$WORK/project" \
	--export-release "WebGPU" "$WORK/export/index.html" > "$WORK/editor.log" 2>&1
[[ -f "$WORK/export/index.html" ]] || { echo "FAIL -- the export failed (log: KEEP=1 $0)"; tail -5 "$WORK/editor.log"; exit 1; }
timeout 120 xvfb-run -a -s "-screen 0 1280x800x24" node "$HERE/run.mjs" "$WORK/export" "$WORK/web" || { echo "FAIL -- the page run failed"; exit 1; }
wait $NATIVE || { echo "FAIL -- the native run failed"; tail -5 "$WORK/native.log"; exit 1; }

python3 -I - "$WORK" << 'PY'
import json, sys
from PIL import Image

work = sys.argv[1]
fail = []
# The middle of each thing's own area, in a 640 x 360 picture (40 pixels to a metre).
areas = {"omni": (80, 180), "spot": (240, 180), "decal": (400, 180), "probe": (560, 180)}
steps = {"omni": "omni", "spot_in_hold": "spot", "spot_after_hold": "spot", "decal": "decal", "probe": "probe", "fog": None}


def means(path):
    img = Image.open(path).convert("RGB")
    out = {}
    for name, (x, y) in areas.items():
        px = list(img.crop((x - 10, y - 10, x + 10, y + 10)).getdata())
        out[name] = [sum(p[c] for p in px) / len(px) for c in range(3)]
    return out


shots = {}
for side in ("native", "web"):
    base = means(f"{work}/{side}/base.png")
    for step, own in steps.items():
        now = shots[side, step] = means(f"{work}/{side}/{step}.png")
        diff = {n: max(abs(a - b) for a, b in zip(now[n], base[n])) for n in areas}
        print(f"{side:6} {step:15} " + "  ".join(f"{n} {d:5.1f}" for n, d in diff.items()))
        for name, d in diff.items():
            if own in (None, name) and d < 15:
                fail.append(f"{side}: {step} does not show at {name}")
            if own not in (None, name) and d > 2:
                fail.append(f"{side}: {step} changes {name}")
for step in steps:
    for name in areas:
        d = max(abs(a - b) for a, b in zip(shots["native", step][name], shots["web", step][name]))
        if d > 4:
            fail.append(f"{step}: the web differs from native at {name} by {d:.1f}")

page = json.load(open(f"{work}/web/page.json"))
if page["errs"]:
    fail.append(f"console errors: {page['errs'][:2]}")
# pso_sc_packed_1, bits 11 to 15: omni, spot, decal, reflection probe, fog.
bits = {}
for m in page["made"]:
    for v in m["constants"].values():
        bits.setdefault(m["step"], set()).add((int(v) >> 11) & 31)
print("pipelines made, by step:", {k: [f"{b:05b}" for b in sorted(v)] for k, v in bits.items()})
OMNI, SPOT = 1, 2
if OMNI | SPOT not in bits.get("spot_in_hold", ()):
    fail.append("the omni light's code was dropped as soon as it left the view")
if not any(b & SPOT and not b & OMNI for b in bits.get("spot_after_hold", ())):
    fail.append("the omni light's code is still there 120 frames after it left the view")
if bits.get("base") != {0}:
    fail.append("the bare scene has code it does not need")
for f in fail:
    print("FAIL --", f)
print("FAIL" if fail else "PASS")
sys.exit(1 if fail else 0)
PY
