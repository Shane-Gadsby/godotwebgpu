#!/usr/bin/env bash
# The volumetric clouds on the web (webgpu_notes/TASKS.md 2.80, "On the web"; board task 155), end to end:
#
#   webgpu_tests/clouds_web/run.sh [outdir] [--selftest]
#
#   1. exports project/ (the clouds) and project_atmosphere/ (the same scene, atmosphere on, no clouds anywhere in the project)
#      with the editor and the nothreads release template in bin/;
#   2. the GATE, both ways, in real-GPU Chrome: the clouds project has the setting's Aerial Perspective and Cloud Shadow bits,
#      reports is_volumetric_clouds_supported(), creates the cloud pass shaders and scene shaders that declare the cloud shadow
#      texture; the control has the clouds' bit off and creates none of them. Any WebGPU validation error fails the run;
#   3. PARITY against native Vulkan: the four shots (cumulus at noon, overcast, sunset, the shadows on the ground) rendered
#      natively and on the web, the mean absolute difference per shot under MAX_MEAN (0.5 of 255; measured 0.02 to 0.09), and
#      the clouds moving the picture by at least 3 against the control's frame (they are really there).
#   Side by side sheets (native left, web right) are written to <outdir>/sheets.
#
# --selftest proves the checks can fail: the gate is asked to expect clouds of the control project, and the parity check is
# run on shots paired wrongly; both must be refused, and the line says OK only if they were.
#
# Hold the GPU lock (pb lock gpu ...). The last line is "CLOUDS_WEB OK" or "CLOUDS_WEB FAIL: <why>".
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
OUT=""
SELFTEST=0
for a in "$@"; do
	case "$a" in
		--selftest) SELFTEST=1 ;;
		*) OUT="$a" ;;
	esac
done
OUT="${OUT:-$(mktemp -d)}"
OUT="$(mkdir -p "$OUT" && cd "$OUT" && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
MAX_MEAN="${MAX_MEAN:-0.5}"
MIN_CLOUDS_DELTA="${MIN_CLOUDS_DELTA:-3}"
fail() { echo "CLOUDS_WEB FAIL: $*"; exit 1; }
web() { xvfb-run -a -s "-screen 0 1920x1080x24" node "$HERE/capture_web.mjs" "$@"; }

echo "== export"
"$HERE/export.sh" "$OUT/exp_clouds" release clouds_web/project > "$OUT/export_clouds.txt" 2>&1 || fail "the clouds export failed (see $OUT/export_clouds.txt)"
"$HERE/export.sh" "$OUT/exp_control" release clouds_web/project_atmosphere > "$OUT/export_control.txt" 2>&1 || fail "the control export failed"

echo "== gate: the project with clouds"
web --dir "$OUT/exp_clouds" --out "$OUT/web" --expect clouds > "$OUT/web_clouds.log" 2>&1 || { tail -5 "$OUT/web_clouds.log"; fail "web run with clouds (see $OUT/web_clouds.log)"; }
grep -E "^(scene_feature|WGSL modules)" "$OUT/web_clouds.log"
echo "== gate: the control project (atmosphere, no clouds)"
web --dir "$OUT/exp_control" --out "$OUT/web_control" --expect none > "$OUT/web_control.log" 2>&1 || { tail -5 "$OUT/web_control.log"; fail "the control project got clouds or errors (see $OUT/web_control.log)"; }
grep -E "^(scene_feature|WGSL modules)" "$OUT/web_control.log"

echo "== native Vulkan"
"$HERE/run_native.sh" "$EDITOR" "$OUT/native" > "$OUT/native.log" 2>&1 || { tail -5 "$OUT/native.log"; fail "the native run (see $OUT/native.log)"; }

echo "== parity"
python3 "$HERE/compare.py" "$OUT/native" "$OUT/web" "$OUT/sheets" --noclouds "$OUT/web_control" --max-mean "$MAX_MEAN" --min-clouds-delta "$MIN_CLOUDS_DELTA" || fail "parity (the numbers above)"

if [[ "$SELFTEST" == 1 ]]; then
	echo "== selftest: each of these must be refused"
	if web --dir "$OUT/exp_control" --out "$OUT/web_selftest" --expect clouds > "$OUT/selftest_gate.log" 2>&1; then
		fail "selftest: the gate accepted the control project as one with clouds"
	fi
	grep -E "problem" "$OUT/selftest_gate.log" | cut -c1-300
	# Native frames paired with the web frames of the *other* shots, which look different: the parity check must object.
	mkdir -p "$OUT/swapped"
	cp "$OUT/web/cumulus_noon.png" "$OUT/swapped/sunset.png"
	cp "$OUT/web/sunset.png" "$OUT/swapped/cumulus_noon.png"
	cp "$OUT/web/overcast.png" "$OUT/swapped/shadows.png"
	cp "$OUT/web/shadows.png" "$OUT/swapped/overcast.png"
	if python3 "$HERE/compare.py" "$OUT/native" "$OUT/swapped" "$OUT/sheets_swapped" --max-mean "$MAX_MEAN" > "$OUT/selftest_parity.log" 2>&1; then
		fail "selftest: the parity check accepted mismatched shots"
	fi
	grep FAIL "$OUT/selftest_parity.log" | head -3
	# And a control that cannot see the clouds: the native frame against itself has no clouds delta to find.
	if python3 "$HERE/compare.py" "$OUT/native" "$OUT/web" "$OUT/sheets_nodelta" --noclouds "$OUT/web" --min-clouds-delta "$MIN_CLOUDS_DELTA" > "$OUT/selftest_delta.log" 2>&1; then
		fail "selftest: a web frame with the clouds in it was taken for a cloudless one"
	fi
	grep FAIL "$OUT/selftest_delta.log" | head -2
fi
echo "CLOUDS_WEB OK"
