#!/usr/bin/env bash
# A viewport's first 3D frame waits for the pipelines that compile in the background, and never at the cost of a picture (board task 1223).
#
#   webgpu_tests/first_draw_wait/run.sh
#
# Exports a scene with three 3D views and loads it in real-GPU Chrome under Xvfb. The main view needs separate specular (subsurface
# scattering); one viewport is drawn a single time, in the first frame, so it must not wait (a green box); one has a transparent background,
# which draws without separate specular (a yellow box). All three must show, with no console error.
# Environment: EDITOR_BIN, TEMPLATE (default this tree's build; its shader toolchain must be the editor's), KEEP=1 keeps the scratch folder,
# MUTATE=1 never draws the one-shot viewport (the check must then fail), MAX_AT_ONCE (default 3): scene pipelines made at once, on the
# browser's GPU thread. The 3 are the one-shot viewport's; without the wait there are 5. Takes about half a minute.
# Exit: 0 pass, 1 fail, 2 skip (no xvfb-run).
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
mkdir -p "$WORK/export" "$WORK/out"
if [[ "${MUTATE:-0}" == 1 ]]; then sed -i "s/^render_target_update_mode = 1$/render_target_update_mode = 0/" "$WORK/project/main.tscn"; fi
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
timeout 900 xvfb-run -a -s "-screen 0 1600x900x24" "$EDITOR" --rendering-driver vulkan --path "$WORK/project" \
	--export-release "WebGPU" "$WORK/export/index.html" > "$WORK/editor.log" 2>&1
[[ -f "$WORK/export/index.shaders.pck" ]] || { echo "FAIL -- the export wrote no shader pack (log: KEEP=1 $0)"; tail -5 "$WORK/editor.log"; exit 1; }
timeout 120 xvfb-run -a -s "-screen 0 1280x800x24" node "$HERE/run.mjs" "$WORK/export" "$WORK/out" || { echo "FAIL -- the page run failed"; exit 1; }

python3 -I - "$WORK/out" "${MAX_AT_ONCE:-3}" << 'PY'
import json, sys
from PIL import Image

out, most = sys.argv[1], int(sys.argv[2])
r = json.load(open(f"{out}/page.json"))
img = Image.open(f"{out}/page.png").convert("RGB")
fail = []
if not r["done"]:
    fail.append("the game never reached its last frame")
if r["errs"]:
    fail.append(f"console errors: {r['errs'][:2]}")
boxes = {
    "red (main view)": ((0, 0, 500, 360), lambda r, g, b: r > 90 and g < 80 and b < 80),
    "blue (main view)": ((0, 0, 500, 360), lambda r, g, b: b > 90 and r < 90 and g < 110),
    "green (drawn once)": ((510, 20, 630, 140), lambda r, g, b: g > 80 and r < 90 and b < 90),
    "yellow (no separate specular)": ((510, 180, 630, 300), lambda r, g, b: r > 90 and g > 80 and b < 90),
}
for name, (area, test) in boxes.items():
    n = sum(test(*p) for p in img.crop(area).getdata())
    print(f"{name}: {n} pixels")
    if n < 500:
        fail.append(f"the {name} box is missing ({n} pixels)")
print(f"scene pipelines: {r['made']['background']} in the background, {r['made']['atOnce']} at once")
if r["made"]["atOnce"] > most:
    fail.append(f"{r['made']['atOnce']} scene pipelines were made at once, expected at most {most}")
print("\n".join("FAIL -- " + f for f in fail) or "PASS")
sys.exit(1 if fail else 0)
PY
