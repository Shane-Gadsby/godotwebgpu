#!/usr/bin/env bash
# The WaterSurface3D ocean on the web (TASKS.md 2.79, board task 150): the FFT runs in a WebGPU export and its output is the
# native Vulkan output.
#
#   webgpu_tests/water_web/run.sh [<scratch_dir>]       needs the editor and the release nothreads web template, a real GPU
#
# 1. exports project/ (an ocean, sun, sky, a beach and a row of buoys on get_height_at()) with the shader baker, under Xvfb
# 2. for each quality (Low to Ultra): reads the GPU's displacement textures back, natively and in real-GPU Chrome, and
#    compares them with the CPU height query at 400 points. The web's gpu_rms and err_rms must equal the native ones
#    (to 1e-4 m): the same FFT, the same spectrum, on both. A web export that fell back to the flat plane prints no VERIFY.
# 3. a frozen frame in Chrome: the simulation is active, and the ocean's material fits the fragment stage's 48 textures.
# Screenshots for a look: scratch/native_q<N>_close.png (native) and scratch/web_q<N>_close.png (web) with SHOTS=1.
# Takes the GPU: hold the lease / `pb lock gpu` first. Prints WATER_WEB OK / WATER_WEB FAILED as its last line.
set -uo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE:-$REPO/bin/godot.web.template_release.wasm32.nothreads.zip}"
SCRATCH="${1:-$(mktemp -d)}"
mkdir -p "$SCRATCH"
SCRATCH="$(cd "$SCRATCH" && pwd)"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "no web template at $TEMPLATE"; exit 1; }
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
if [[ -z "${WATER_WEB_INNER:-}" ]]; then
	WATER_WEB_INNER=1 exec xvfb-run -a -s "-screen 0 1920x1080x24" "$0" "$@"
fi
failed=0
fail() { echo "FAIL: $*"; failed=1; }

PROJECT="$SCRATCH/project"
OUT="$SCRATCH/export"
rm -rf "$PROJECT" "$OUT"
cp -r "$HERE/project" "$PROJECT"
mkdir -p "$OUT"
cat > "$PROJECT/export_presets.cfg" <<PRESET
[preset.0]

name="WebGPU"
platform="Web"
runnable=true
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path="$OUT/index.html"
script_export_mode=1

[preset.0.options]

custom_template/debug=""
custom_template/release="$TEMPLATE"
variant/extensions_support=false
variant/thread_support=false
html/export_icon=false
html/canvas_resize_policy=2
PRESET
"$EDITOR" --headless --path "$PROJECT" --import >/dev/null 2>&1 || true
"$EDITOR" --rendering-driver vulkan --path "$PROJECT" --export-release "WebGPU" "$OUT/index.html" >"$SCRATCH/export.log" 2>&1 || fail "export (see $SCRATCH/export.log)"
[[ -f "$OUT/index.wasm" ]] || { echo "no export in $OUT"; echo "WATER_WEB FAILED"; exit 1; }

# err_rms and gpu_rms of a VERIFY line.
field() { sed -n "s/.*VERIFY q=[0-9]* .*$2=\([0-9.e-]*\).*/\1/p" <<<"$1" | head -1; }

for q in 0 1 2 3; do
	nat="$("$EDITOR" --path "$PROJECT" --rendering-driver vulkan --resolution 1280x720 --fixed-fps 60 -- --q=$q --mode=verify --beach=0 2>&1 | grep "VERIFY q=" | head -1)"
	web="$(node "$HERE/web_check.mjs" --dir "$OUT" --query "?q=$q&mode=verify&beach=0" --wait "VERIFY q=" 2>&1 | grep "VERIFY q=" | head -1)"
	[[ -n "$nat" ]] || { fail "q=$q: native printed no VERIFY"; continue; }
	[[ -n "$web" ]] || { fail "q=$q: the web export printed no VERIFY (flat plane fallback, or no GPU data back)"; continue; }
	echo "q=$q native: ${nat#VERIFY }"
	echo "q=$q web:    ${web#*VERIFY }"
	for k in gpu_rms err_rms err_max; do
		a="$(field "$nat" $k)"
		b="$(field "$web" $k)"
		python3 - "$a" "$b" <<'PY' || fail "q=$q: $k differs, native $a web $b"
import sys
a, b = float(sys.argv[1]), float(sys.argv[2])
sys.exit(0 if abs(a - b) < 1e-4 else 1)
PY
	done
	if [[ "${SHOTS:-0}" == 1 ]]; then
		"$EDITOR" --path "$PROJECT" --rendering-driver vulkan --resolution 1280x720 --fixed-fps 60 -- --q=$q --mode=shot --out="$SCRATCH" >/dev/null 2>&1
		node "$HERE/web_check.mjs" --dir "$OUT" --query "?q=$q&mode=shot" --wait FROZEN --png "$SCRATCH/web_q${q}_close.png" >/dev/null 2>&1
	fi
done

shot="$(node "$HERE/web_check.mjs" --dir "$OUT" --query "?q=1&mode=shot" --wait FROZEN 2>&1)"
echo "$shot"
grep -q "sim_active=true" <<<"$shot" || fail "the web ocean is not simulating (sim_active)"
frag="$(sed -n 's/^max fragment sampled textures \([0-9]*\) of.*/\1/p' <<<"$shot")"
[[ -n "$frag" && "$frag" -le 48 ]] || fail "fragment stage sampled textures: ${frag:-unknown}"

if [[ $failed == 0 ]]; then
	echo "WATER_WEB OK"
else
	echo "WATER_WEB FAILED"
	exit 1
fi
