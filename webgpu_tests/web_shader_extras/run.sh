#!/usr/bin/env bash
# The web export's deferred shader extras (<name>.shaders_extra.bin) are fetched only when a shader in them is used (board task 800).
#
#   webgpu_tests/web_shader_extras/run.sh
#
# Exports a project the baker takes for 2D (no 3D class name in any file) whose script makes a 3D scene at run time and
# turns TAA on, with the names built from pieces so the scan cannot see them: the export defers the scene shaders and the
# advanced group to the extras, and writes the extras' listing into the startup shader pack (extras_index.bin). Then in
# real-GPU Chrome under Xvfb it loads the page twice:
#   none     the game draws nothing in 3D: index.shaders_extra.bin must NOT be fetched;
#   scene3d  the game builds the scene (page address #3d) and the server sends the extras 3 s late: the extras must be
#            fetched, the 3D view must wait for them instead of compiling (at most 80 stages translated, task 803), the
#            picture must show the red box and the blue sphere, and the console must have no error;
#   failed   the same, but the extras are a 404: the game must give up waiting, compile and draw the same picture.
# Playwright is the forward_plus tier's (npm install in ../forward_plus).
# Environment: EDITOR_BIN, TEMPLATE (a WebGPU nothreads web template whose shader toolchain id is the editor's; default this
# tree's bin/godot.web.template_release.wasm32.nothreads.dlink.zip), KEEP=1 keeps the scratch folder, MUTATE=1 makes the page fetch the extras at start (the check must then fail). Takes about 1 minute.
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
for f in index.shaders.pck index.shaders_extra.bin; do
	[[ -f "$WORK/export/$f" ]] || { echo "FAIL -- the export wrote no $f (log: KEEP=1 $0)"; tail -5 "$WORK/editor.log"; exit 1; }
done
grep -aq "extras_index.bin" "$WORK/export/index.shaders.pck" || { echo "FAIL -- the startup shader pack has no extras_index.bin"; exit 1; }

if [[ "${MUTATE:-0}" == 1 ]]; then
	# The check must be able to fail: the page fetches the extras at start again, as before task 800.
	python3 -I - "$WORK/export/index.js" << 'PY'
import sys
s = open(sys.argv[1]).read()
a = "// (onShaderExtrasRequest, below) the first time a shader in them is used."
assert a in s, "the shell has changed: update this mutation"
open(sys.argv[1], "w").write(s.replace(a, a + "\nif (me.config.shaderExtras) { me.loadShaderExtras(me.config.shaderExtras); }", 1))
PY
fi

timeout 600 xvfb-run -a -s "-screen 0 1280x800x24" node "$HERE/run.mjs" "$WORK/export" "$WORK/out" || { echo "FAIL -- the page run failed"; exit 1; }

python3 -I - "$WORK/out" << 'PY'
import json, sys
from PIL import Image

out = sys.argv[1]
fail = []
runs = {m: json.load(open(f"{out}/{m}.json")) for m in ("none", "scene3d", "failed")}
for m, r in runs.items():
    files = [s["file"] for s in r["served"]]
    if "index.shaders.pck" not in files:
        fail.append(f"{m}: the startup shader pack was not fetched")
    if not r["done"]:
        fail.append(f"{m}: the game never reached its last frame")
    if r["errs"]:
        fail.append(f"{m}: console errors: {r['errs'][:2]}")
none_fetched = any(s["file"] == "index.shaders_extra.bin" for s in runs["none"]["served"])
scene_fetched = any(s["file"] == "index.shaders_extra.bin" for s in runs["scene3d"]["served"])
if none_fetched:
    fail.append("none: the page fetched the deferred shader extras although the game never drew a shader in them")
if not scene_fetched:
    fail.append("scene3d: the page never fetched the deferred shader extras although the game turned TAA on")
# The 3D view waits for the extras instead of compiling them: the burst of translations (about 200 when it compiles) is
# gone. The engine's own shaders that no export bakes are still translated.
translated = {m: runs[m]["bench"][-1]["sh"]["translated"] if runs[m]["bench"] else -1 for m in runs}
if not 0 <= translated["scene3d"] <= 80:
    fail.append(f"scene3d: {translated['scene3d']} shader stages were translated in the browser, expected at most 80 (waiting for the extras)")
for m in ("scene3d", "failed"):
    img = Image.open(f"{out}/{m}.png").convert("RGB")
    px = img.load()
    red = blue = 0
    for y in range(img.height):
        for x in range(img.width):
            r, g, b = px[x, y]
            if r > 120 and g < 70 and b < 70:
                red += 1
            elif b > 120 and r < 70 and g < 160:
                blue += 1
    if red < 500 or blue < 500:
        fail.append(f"{m}: the picture does not show the box and sphere (red {red}, blue {blue} pixels)")
    print(f"{m}: translated {translated[m]}, red {red} blue {blue} pixels")
print(f"none: extras fetched {none_fetched}; scene3d: extras fetched {scene_fetched}")
if fail:
    print("FAIL -- " + "; ".join(fail))
    sys.exit(1)
print("PASS")
PY
