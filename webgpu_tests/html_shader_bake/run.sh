#!/usr/bin/env bash
# The shaders HtmlView builds from code are in a web export's shader bake (webgpu_notes/TASKS.md 2.92, board task 203).
#
#   webgpu_tests/html_shader_bake/run.sh [--skip-web] [--out <dir>]
#
# A shader made with RenderingServer::shader_set_code is no resource, so the baker's scan never found the painter's: the first
# HTML frame of a web export compiled them from GLSL in wasm (a stutter, and on WebGPU a synchronous pipeline compile on the
# GPU process's main thread). The module's export plugin (modules/html_ui/editor/html_ui_export_plugin.*) now makes them in the
# editor before the bake. This exports the fixture project four ways with the setting html_ui/export/bake_shaders:
#   never    = 2: what the export held before
#   always   = 1
#   auto     = 0, on a project that uses HtmlView (the default)
#   auto3d   = 0, on a project that names HtmlView3D in code (the baker's scan skips comments) and one -godot-effect
#   control  = 0, on a project that does not
# and check_html_bake_packs.py compares their shader packs (the entries always adds are the painter's). Then, in headed system Chrome on the
# real GPU (the browser-gpu procedure's harness, under xvfb-run), the never and always exports run the page and report the time
# of their first frames and every "Shader cache miss" line of the engine's verbose log: always must have none for the painter.
# Environment: EDITOR_BIN, TEMPLATE_ZIP (a WebGPU nothreads web template whose shader toolchain id is the editor's), SCRATCH, PB.
# Exit: 0 pass, 1 fail, 2 skip (no xvfb-run).
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE_ZIP:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.zip}"
PB="${PB:-/media/media-server-storage/servers/project-boards/bin/pb}"
SKIP_WEB=0
OUT=""
while [[ $# -gt 0 ]]; do
	case "$1" in
		--skip-web) SKIP_WEB=1 ;;
		--out) OUT="$2"; shift ;;
		*) echo "unknown argument $1" >&2; exit 2 ;;
	esac
	shift
done
command -v xvfb-run > /dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
[[ -x "$EDITOR" ]] || { echo "FAIL -- no editor at $EDITOR"; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "FAIL -- no web template at $TEMPLATE"; exit 1; }
WORK="${SCRATCH:-$(mktemp -d)}"
OUT="${OUT:-$WORK/results}"
mkdir -p "$WORK" "$OUT"
export WEBGPU_BAKE_CACHE=0

export_variant() { # <name> <bake_shaders setting> <project: html|html3d|plain>
	local name="$1" setting="$2" kind="$3" proj="$WORK/p_$1"
	rm -rf "$proj" "$WORK/web_$name"
	cp -r "$HERE/project" "$proj"
	sed -i "s|@TEMPLATE@|$TEMPLATE|g" "$proj/export_presets.cfg"
	printf '\n[html_ui]\n\nexport/bake_shaders=%s\n' "$setting" >> "$proj/project.godot"
	if [[ "$kind" == html3d ]]; then
		# Code, not a comment: the baker's scan skips comment lines, and it is what takes the project for 3D (task 802).
		printf '\nfunc _unused_3d() -> void:\n\tvar _quad := HtmlView3D.new()\n' >> "$proj/main.gd"
		# And one of the five -godot-effect names: an export bakes only the named ones (task 818).
		printf '\nvar _effect := "-godot-effect: glow"\n' >> "$proj/main.gd"
	fi
	if [[ "$kind" == plain ]]; then
		printf 'extends Control\n\nfunc _ready() -> void:\n\tpass\n' > "$proj/main.gd"
	fi
	"$EDITOR" --headless --path "$proj" --import > /dev/null 2>&1 || true
	mkdir -p "$WORK/web_$name"
	timeout 900 xvfb-run -a -s "-screen 0 1600x900x24" "$EDITOR" --verbose --rendering-driver vulkan --path "$proj" \
		--export-release "Web" "$WORK/web_$name/index.html" > "$WORK/export_$name.log" 2>&1
	[[ -f "$WORK/web_$name/index.shaders.pck" ]] || { echo "FAIL -- $name: no shader pack (log: $WORK/export_$name.log)"; tail -5 "$WORK/export_$name.log"; exit 1; }
	echo "exported $name: $(grep -c 'Shader baker: baking' "$WORK/export_$name.log") baked versions, $(grep -c 'made for the shader bake' "$WORK/export_$name.log") plugin line(s)"
}

export_variant never 2 html
export_variant always 1 html
export_variant auto 0 html
export_variant auto3d 0 html3d
export_variant control 0 plain
python3 "$HERE/check_html_bake_packs.py" "$WORK/web_never/index.shaders.pck" "$WORK/web_always/index.shaders.pck" "$WORK/web_auto/index.shaders.pck" "$WORK/web_auto3d/index.shaders.pck" "$WORK/web_control/index.shaders.pck" | tee "$OUT/packs.txt"
packs_rc=${PIPESTATUS[0]}
echo "-- the check must be able to fail (MUTATE=1 hands it the never pack as always)"
if MUTATE=1 python3 "$HERE/check_html_bake_packs.py" "$WORK/web_never/index.shaders.pck" "$WORK/web_always/index.shaders.pck" "$WORK/web_auto/index.shaders.pck" "$WORK/web_auto3d/index.shaders.pck" "$WORK/web_control/index.shaders.pck" > "$OUT/mutated.txt"; then
	echo "FAIL -- the pack check passed with the painter's shaders left out"
	exit 1
fi
echo "the mutated check fails, as it must"
[[ "$packs_rc" == 0 ]] || exit 1
[[ "$SKIP_WEB" == 1 ]] && exit 0

HARNESS="$WORK/chrome/chrome-harness.mjs"
[[ -f "$HARNESS" ]] || "$PB" proc browser-gpu --files "$WORK/chrome" > /dev/null || { echo "FAIL -- cannot fetch the browser harness with pb"; exit 1; }
for name in never always; do
	# The verbose engine log is what names a cache miss.
	sed -i 's/"args":\[\]/"args":["--verbose"]/' "$WORK/web_$name/index.html"
	grep -q -- '--verbose' "$WORK/web_$name/index.html" || { echo "FAIL -- $name: the page's GODOT_CONFIG has no args to add --verbose to"; exit 1; }
	for rep in 1 2; do
		HARNESS_HIDDEN_DISPLAY=1 timeout 400 xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run_chrome.mjs" "$HARNESS" "$WORK/web_$name" "$OUT/web_${name}_$rep.json" | sed "s/^/$name run $rep: /"
	done
done
python3 - "$OUT" << 'PY'
import json, sys
out = sys.argv[1]
bad = 0
for name in ("never", "always"):
    for rep in (1, 2):
        r = json.load(open(f"{out}/web_{name}_{rep}.json"))
        frames = r["frame_ms"]
        miss = r["misses"]
        print(f"{name} run {rep}: first frames ms {frames[:6]}  max {max(frames):.1f}  cache misses {len(miss)}")
        if name == "always" and miss:
            bad += 1
            for m in miss[:6]:
                print("   ", m[:160])
        if name == "never" and not miss:
            bad += 1
            print("    the never export had no cache miss: the test would not notice a missing bake")
print("PASS -- no shader cache miss in the always export, and the never export has some" if not bad else "FAIL")
sys.exit(1 if bad else 0)
PY
