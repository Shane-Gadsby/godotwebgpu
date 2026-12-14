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
# 4. the underwater view (TASKS.md 2.85, board task 151): the camera dives through the sea (mode=dive). Above it, no underwater
#    pass; below it, camera_submerged_changed has fired and the pass is drawn; the frames differ from the above water ones
#    (red absorbed) and from the effect-off run; the web matches native Vulkan on the same poses; the device reports no
#    validation errors. UW_OFF=1 runs the checks with underwater_effect off, which must FAIL (it proves they can).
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

# ONLY_UW=1 runs just the underwater section (4).
for q in ${ONLY_UW:+} $([[ "${ONLY_UW:-0}" == 1 ]] || echo 0 1 2 3); do
	[[ -n "$q" ]] || continue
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

if [[ "${ONLY_UW:-0}" != 1 ]]; then
shot="$(node "$HERE/web_check.mjs" --dir "$OUT" --query "?q=1&mode=shot" --wait FROZEN 2>&1)"
echo "$shot"
grep -q "sim_active=true" <<<"$shot" || fail "the web ocean is not simulating (sim_active)"
frag="$(sed -n 's/^max fragment sampled textures \([0-9]*\) of.*/\1/p' <<<"$shot")"
[[ -n "$frag" && "$frag" -le 48 ]] || fail "fragment stage sampled textures: ${frag:-unknown}"
fi

# --- 4. underwater ----------------------------------------------------------------------------------------------------------
UWX=""
[[ "${UW_OFF:-0}" == 1 ]] && UWX="&uw_off=1"
STATS="$HERE/image_stats.py"
declare -A POSE_AT=([above]=0 [waterline]=84 [below]=240)
for name in above waterline below; do
	at=${POSE_AT[$name]}
	"$EDITOR" --path "$PROJECT" --rendering-driver vulkan --resolution 1280x720 --fixed-fps 60 -- --mode=dive --at=$at --name=$name --out="$SCRATCH" ${UW_OFF:+--uw_off=1} 2>&1 | grep "^UW " | head -1 > "$SCRATCH/native_uw_$name.txt"
	out="$(node "$HERE/web_check.mjs" --dir "$OUT" --query "?mode=dive&at=$at&name=$name$UWX" --wait FROZEN --png "$SCRATCH/web_dive_$name.png" 2>&1)"
	echo "$out" | grep "^UW \|^GPU_ERRORS" | sed "s/^/web $name: /"
	echo "native $name: $(cat "$SCRATCH/native_uw_$name.txt")"
	grep -q "^GPU_ERRORS 0" <<<"$out" || fail "$name: the web device reported GPU errors"
	uw="$(grep "^UW " <<<"$out" | head -1)"
	want_under=false; [[ $name == below ]] && want_under=true
	[[ $name == waterline ]] && want_under=any
	if [[ $want_under != any ]]; then
		grep -q "camera_underwater=$want_under active=$want_under" <<<"$uw" || fail "$name: expected camera_underwater=$want_under and the pass active=$want_under, got: $uw"
	fi
done
# Frames: the dive below the surface has lost its red against the one above, and the web is close to native.
read -r ar ag ab <<<"$(python3 "$STATS" mean "$SCRATCH/web_dive_above.png")"
read -r br bg bb <<<"$(python3 "$STATS" mean "$SCRATCH/web_dive_below.png")"
echo "web mean colour above: $ar $ag $ab, below: $br $bg $bb"
python3 - "$ar" "$ab" "$br" "$bb" <<'PY' || fail "the frame below the surface is not blue-green tinted against the one above (red/blue ratio)"
import sys
ar, ab, br, bb = map(float, sys.argv[1:5])
sys.exit(0 if (br / bb) < 0.6 * (ar / ab) else 1)
PY
for name in above below; do
	d="$(python3 "$STATS" diff "$SCRATCH/native_dive_$name.png" "$SCRATCH/web_dive_$name.png")"
	echo "$name: native vs web mean abs difference $d / 255"
	python3 - "$d" "${UW_DIFF_MAX:-12}" <<'PY' || fail "$name: the web frame is far from the native one"
import sys
sys.exit(0 if float(sys.argv[1]) < float(sys.argv[2]) else 1)
PY
done
# The signal: a dive plays through once, so camera_submerged_changed fires twice (down, up), and the pass is drawn between.
dive="$(node "$HERE/web_check.mjs" --dir "$OUT" --query "?mode=dive$UWX" --wait DIVE_DONE 2>&1)"
echo "$dive" | grep "SUBMERGED\|DIVE_DONE\|GPU_ERRORS"
grep -q "DIVE_DONE signals=2 " <<<"$dive" || fail "the web dive did not fire camera_submerged_changed exactly twice"
frames="$(sed -n 's/.*active_frames=\([0-9]*\).*/\1/p' <<<"$dive" | head -1)"
[[ -n "$frames" && "$frames" -gt 150 ]] || fail "the underwater pass was drawn on ${frames:-no} frames of the dive"
grep -q "^GPU_ERRORS 0" <<<"$dive" || fail "the web dive reported GPU errors"
natdive="$("$EDITOR" --path "$PROJECT" --rendering-driver vulkan --resolution 1280x720 --fixed-fps 60 -- --mode=dive ${UW_OFF:+--uw_off=1} 2>&1 | grep "SUBMERGED\|DIVE_DONE")"
echo "native: $(tr '\n' ' ' <<<"$natdive")"
nf="$(sed -n 's/.*active_frames=\([0-9]*\).*/\1/p' <<<"$natdive" | head -1)"
python3 - "${nf:-0}" "${frames:-0}" <<'PY' || fail "the underwater pass was drawn on a different number of frames than natively (native $nf, web $frames)"
import sys
sys.exit(0 if abs(int(sys.argv[1]) - int(sys.argv[2])) <= 4 else 1)
PY

if [[ $failed == 0 ]]; then
	echo "WATER_WEB OK"
else
	echo "WATER_WEB FAILED"
	exit 1
fi
