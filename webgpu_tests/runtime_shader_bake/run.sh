#!/usr/bin/env bash
# The shaders the engine only makes while a game runs are in a web export's shader bake (webgpu_notes/TASKS.md, tasks 1207 and 1208).
#
#   webgpu_tests/runtime_shader_bake/run.sh
#
# Exports the fixture project (Trail3D, the weather's rain, lens drops and spray, HtmlView with its colour vision filter,
# HtmlView3D with mipmaps, camera local exposure, water, sand, heightmap terrain, LightBeam2D, a CSS shader, an item dragged off a 3D quad) and runs it in headed system Chrome on the real GPU (the browser-gpu
# procedure's harness, under xvfb-run). The engine's verbose log must hold no "Shader cache miss" line.
# It can fail: EDITOR_BIN pointed at an editor built without the task's change lists the misses (the template may stay the same).
# Take "pb lock gpu" around it. Environment: EDITOR_BIN, TEMPLATE_ZIP (a WebGPU nothreads web template whose shader
# toolchain id is the editor's), SCRATCH, PB.
# Exit: 0 pass, 1 fail, 2 skip (no xvfb-run).
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE_ZIP:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.zip}"
PB="${PB:-pb}"
command -v xvfb-run > /dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
[[ -x "$EDITOR" ]] || { echo "FAIL -- no editor at $EDITOR"; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "FAIL -- no web template at $TEMPLATE"; exit 1; }
WORK="${SCRATCH:-$(mktemp -d)}"
mkdir -p "$WORK/web"
export WEBGPU_BAKE_CACHE=0
# The editor's own settings and caches, not the user's. pb is run without them, or it loses its login.
export XDG_CONFIG_HOME="$WORK/xdg/config" XDG_DATA_HOME="$WORK/xdg/data" XDG_CACHE_HOME="$WORK/xdg/cache"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME"

rm -rf "$WORK/project"
cp -r "$HERE/project" "$WORK/project"
sed -i "s|@TEMPLATE@|$TEMPLATE|g" "$WORK/project/export_presets.cfg"
"$EDITOR" --headless --path "$WORK/project" --import > /dev/null 2>&1 || true
timeout 900 xvfb-run -a -s "-screen 0 1600x900x24" "$EDITOR" --verbose --rendering-driver vulkan --path "$WORK/project" \
	--export-release "Web" "$WORK/web/index.html" > "$WORK/export.log" 2>&1
[[ -f "$WORK/web/index.shaders.pck" ]] || { echo "FAIL -- no shader pack (log: $WORK/export.log)"; tail -5 "$WORK/export.log"; exit 1; }
# The verbose engine log is what names a cache miss.
sed -i 's/"args":\[\]/"args":["--verbose"]/' "$WORK/web/index.html"
grep -q -- '--verbose' "$WORK/web/index.html" || { echo "FAIL -- the page's GODOT_CONFIG has no args to add --verbose to"; exit 1; }

HARNESS="$WORK/chrome/chrome-harness.mjs"
[[ -f "$HARNESS" ]] || env -u XDG_CONFIG_HOME -u XDG_DATA_HOME -u XDG_CACHE_HOME "$PB" proc browser-gpu --files "$WORK/chrome" > /dev/null || { echo "FAIL -- cannot fetch the browser harness with pb"; exit 1; }
rm -f "$WORK/run.json"
HARNESS_HIDDEN_DISPLAY=1 timeout 400 xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/../html_shader_bake/run_chrome.mjs" "$HARNESS" "$WORK/web" "$WORK/run.json"
python3 - "$WORK/run.json" << 'PY'
import json, re, sys
r = json.load(open(sys.argv[1]))
log = open(sys.argv[1] + ".log", errors="replace").read()
stages = [s for s in r["stages"] if s != "warmup"]
bad = []
if len(stages) != 20:
    bad.append(f"ran {len(stages)} of 20 stages")
if not r["dragged"]:
    bad.append("no quad was made for the dragged item, so its shader was not used")
if "SHA256:" not in log:
    bad.append("the engine's log is not verbose, so a miss would not be seen")
if "SCRIPT ERROR" in log:
    bad.append("the project's script failed")
stage = "startup"
for line in log.splitlines():
    text = line.split("\t", 1)[-1]
    if text.startswith("STAGE "):
        stage = text[6:]
    m = re.match(r"Shader cache miss for (\w+)", text)
    # The ocean's two compute shaders compile in a few milliseconds and are not baked (task 1208).
    if m and m[1] not in ("OceanFftShaderRD", "WaterShoreShaderRD"):
        bad.append(f"cache miss in {stage}: {m[1]}")
for b in bad:
    print("   ", b)
print("FAIL" if bad else "PASS -- no shader cache miss")
sys.exit(1 if bad else 0)
PY
