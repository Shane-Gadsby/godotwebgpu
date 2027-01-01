#!/usr/bin/env bash
# The lighting truth tier: two rooms (a window, a doorway, a windowless room, props, head-sized spheres) rendered with each
# bounce light method and compared, region by region, with a path traced picture of the same scene (truth/, Blender Cycles,
# 1024 samples, 32 bounces; truth.py regenerates it). Lighting changes are judged by these numbers, not by eye.
#
#   run.sh <godot editor binary> [out dir]        native Vulkan Forward+ (about three minutes on an RTX 4080)
#   VARIANTS=base,rtgi_high run.sh ...            only those variants (rows of the others are not checked)
#   run.sh --web <godot editor binary> [out dir]  the methods WebGPU has (SDFGI, VoxelGI) in a web export, real GPU Chrome
#
# Variants: direct (sun only: the calibration row), base (no GI), sdfgi (defaults), sdfgi_occ (0.1 m cells, occlusion),
# sdfgi_y75 (sdfgi_occ at the default Y scale), sdfgi_occ_r16 (sdfgi_occ with 16 probe rays),
# voxelgi, rtgi_low, rtgi_high, rtrefl (ray traced reflections of what is behind the camera, in a mirror), preset,
# rtgi_high_every_hit (project setting rendering/raytracing/global_illumination/environment_rays),
# rtgi_high_cache and rtrefl_cache (the same with the world radiance cache), preset,
# preset_rt and preset_lighter (CinematicPreset's lighting half: the tier without and with ray tracing, and the lighter
# tier). rtgi_*, rtrefl and preset_rt need hardware ray tracing and SKIP without. Each region's brightness over the truth and its mean
# absolute error must be inside expected.json. Sheets (truth first) are written to <out>/sheets.
# Takes `pb lock gpu` for the render when pb is on the PATH (PB=/path/to/pb to pick one, PB= for none).
# Exit 0 all rows in range, 1 a row out of range or a capture that failed.
set -uo pipefail
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
source "$HERE/../lib/silent.sh"
export PULSE_SINK=claude_silent
WEB=0
[[ "${1:-}" == --web ]] && { WEB=1; shift; }
B=${1:?usage: run.sh [--web] <godot editor binary> [out dir]}
B=$(cd "$(dirname "$B")" && pwd)/$(basename "$B")
OUT=${2:-$(mktemp -d)}
mkdir -p "$OUT/captures"
rm -f "$OUT"/captures/*.f32 "$OUT"/captures/*.exr "$OUT"/{started,walked}/*.f32 "$OUT"/{started,walked}/*.exr

# The lock is taken outside the XDG override below: pb loses its login under it.
PB=${PB-$(command -v pb || true)}
LOCK="lighting-truth-$$"
if [[ -n "$PB" ]]; then
	"$PB" lock gpu --name "$LOCK" --ttl 10m --wait --timeout 90m || { echo "no GPU lock"; exit 1; }
	trap '"$PB" unlock gpu --name "$LOCK" >/dev/null' EXIT
fi
XDG=$OUT/xdg
mkdir -p "$XDG/config" "$XDG/data" "$XDG/cache"
isolated() { XDG_CONFIG_HOME=$XDG/config XDG_DATA_HOME=$XDG/data XDG_CACHE_HOME=$XDG/cache "$@"; }

if [[ $WEB == 1 ]]; then
	VARIANTS=${VARIANTS:-sdfgi,sdfgi_occ,sdfgi_y75,sdfgi_occ_r16,voxelgi,preset,preset_lighter}
	TEMPLATE=$HERE/../../bin/godot.web.template_release.wasm32.nothreads.zip
	[[ -f "$TEMPLATE" ]] || { echo "SKIP $VARIANTS (web): no $TEMPLATE"; exit 0; }
	# Exported from a throwaway copy, so another build's baked shaders never come along.
	WORK=$(mktemp -d)
	cp -r "$HERE/project/." "$WORK/"
	rm -rf "$WORK/.godot" "$OUT/export"
	sed -i "s|\.\./\.\./\.\./bin|$(cd "$HERE/../.." && pwd)/bin|" "$WORK/export_presets.cfg"
	mkdir -p "$OUT/export"
	isolated timeout 600 "$B" --headless --path "$WORK" --import >"$OUT/import.log" 2>&1
	isolated timeout 900 nice xvfb-run -a "$B" --path "$WORK" --rendering-driver vulkan --export-release Web "$OUT/export/index.html" >"$OUT/export.log" 2>&1
	rm -rf "$WORK"
	[[ -f "$OUT/export/index.html" ]] || { echo "FAIL: no web export (see $OUT/export.log)"; exit 1; }
	timeout -k 10 480 xvfb-run -a -s "-screen 0 1920x1080x24" node "$HERE/capture_web.mjs" --dir "$OUT/export" --out "$OUT/captures" --variants "$VARIANTS" >"$OUT/web.log" 2>&1 ||
		{ echo "FAIL: the web capture (see $OUT/web.log)"; tail -5 "$OUT/web.log"; exit 1; }
	# The scroll test, as below.
	STARTED=()
	if [[ ",$VARIANTS," == *,sdfgi_y75,* ]]; then
		for how in started walked; do
			WALK=(); [[ $how == walked ]] && WALK=(--walk)
			timeout -k 10 480 xvfb-run -a -s "-screen 0 1920x1080x24" node "$HERE/capture_web.mjs" --dir "$OUT/export" --out "$OUT/$how" --variants sdfgi_y75 --cams b_in "${WALK[@]}" >"$OUT/$how.log" 2>&1 ||
				{ echo "FAIL: the $how capture (see $OUT/$how.log)"; tail -5 "$OUT/$how.log"; exit 1; }
		done
		STARTED=(--started "$OUT/started" --walked "$OUT/walked")
	fi
	LOG=$OUT/web.log
	EXPECTED=$HERE/expected_web.json
else
	VARIANTS=${VARIANTS:-direct,base,sdfgi,sdfgi_occ,sdfgi_y75,sdfgi_occ_r16,voxelgi,rtgi_low,rtgi_high,rtgi_high_every_hit,rtrefl,rtgi_high_cache,rtrefl_cache,preset,preset_rt,preset_lighter}
	WORK=$(mktemp -d)
	cp -r "$HERE/project/." "$WORK/"
	rm -rf "$WORK/.godot"
	isolated timeout 600 "$B" --headless --path "$WORK" --import >"$OUT/import.log" 2>&1
	isolated timeout 900 nice xvfb-run -a -s "-screen 0 1920x1080x24" "$B" --path "$WORK" --rendering-driver vulkan --resolution 1280x720 --audio-driver Dummy -- "$OUT/captures" "$VARIANTS" a_patch,a_away,b_in >"$OUT/godot.log" 2>&1
	# The scroll test: b_in again, by a camera that starts there and by one that walks in from room A. Once settled the
	# pictures have to be the same one, as has the one above, which jumped there.
	STARTED=()
	if [[ ",$VARIANTS," == *,sdfgi_y75,* ]]; then
		for how in started walked; do
			WALK=(); [[ $how == walked ]] && WALK=(walk)
			isolated timeout 600 nice xvfb-run -a -s "-screen 0 1920x1080x24" "$B" --path "$WORK" --rendering-driver vulkan --resolution 1280x720 --audio-driver Dummy -- "$OUT/$how" sdfgi_y75 b_in "${WALK[@]}" >"$OUT/$how.log" 2>&1
			grep -q LIGHTING_TRUTH_DONE "$OUT/$how.log" || { echo "FAIL: the $how capture did not finish (see $OUT/$how.log)"; exit 1; }
		done
		STARTED=(--started "$OUT/started" --walked "$OUT/walked")
	fi
	# The switched off lamp (gi.gd's lamp()): with the world radiance cache the room has to follow within a second.
	LAMP=0
	if [[ ",$VARIANTS," == *,rtgi_high_cache,* ]]; then
		isolated timeout 600 nice xvfb-run -a -s "-screen 0 1920x1080x24" "$B" --path "$WORK" --rendering-driver vulkan --resolution 1280x720 --audio-driver Dummy --fixed-fps 60 -- "$OUT/lamp" lamp >"$OUT/lamp.log" 2>&1
		grep -q '^SKIP' "$OUT/godot.log" || python3 - "$OUT/lamp.log" <<'PY' || LAMP=1
import json, sys
lines = [l for l in open(sys.argv[1]) if l.startswith("LAMP ")]
if not lines:
    sys.exit("FAIL lamp: no result (see %s)" % sys.argv[1])
r = json.loads(lines[0][5:])
left = (r["after_1s"] - r["settled"]) / max(r["on"] - r["settled"], 1e-9)
ok = r["on"] > 2.0 * r["settled"] and left <= 0.1
print("%s lamp: on %.4f, a second after off %.4f, settled %.4f: %.1f%% of its light left (allowed 10%%)" % ("OK" if ok else "FAIL", r["on"], r["after_1s"], r["settled"], 100 * left))
sys.exit(0 if ok else 1)
PY
	fi
	rm -rf "$WORK"
	LOG=$OUT/godot.log
	EXPECTED=$HERE/expected.json
fi
grep -q LIGHTING_TRUTH_DONE "$LOG" || { echo "FAIL: the capture did not finish (see $LOG)"; tail -20 "$LOG"; exit 1; }
grep -E "ADAPTER|^SKIP|^FAILED" "$LOG"
if [[ -n "$PB" ]]; then
	"$PB" unlock gpu --name "$LOCK" >/dev/null
	trap - EXIT
fi
SKIPPED=$(grep -oE "^SKIP [a-z0-9_]+" "$LOG" | awk '{print $2}' | paste -sd,)
python3 "$HERE/analyse.py" "$OUT/captures" --expected "$EXPECTED" --sheets "$OUT/sheets" --skipped "$SKIPPED" "${STARTED[@]}" | tee "$OUT/table.txt"
status=${PIPESTATUS[0]}
[[ ${LAMP:-0} == 0 ]] || status=1
echo "captures, sheets and logs in $OUT"
exit "$status"
