#!/usr/bin/env bash
# Shaders that wait for their first use (board task 529): the tonemap's camera effects variants, the atmosphere, volumetric
# clouds, GTAO, the camera finish pass, GPU driven culling, virtual geometry and particle lights load nothing with the engine.
# A game that never uses them used to hold 24 shader variants (4 MB of heap) for them. On native Vulkan Forward+, in a window
# under Xvfb: each arm draws a small scene from an empty shader cache (the user cache, which the engine fills as it compiles), and
# the cache files that exist afterwards say which shaders were loaded. The "plain" arm must have none of the on-demand
# shaders and only the base tonemap group; the "features" arm turns on atmosphere, clouds, GTAO and film grain, and must have
# each one (the control: without it a broken test passes).
# Usage: run.sh [godot binary]   (default bin/godot.linuxbsd.editor.x86_64); about 40 s.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp "$HERE/main.gd" "$WORK/"
printf 'config_version=5\n[application]\nconfig/name="on_demand_shaders"\n[rendering]\nrenderer/rendering_method="forward_plus"\nenvironment/ssao/method=1\n' > "$WORK/project.godot"

fail=0
# Cache files of one shader, after a run (a group's compile writes one file under shader_cache/<shader>/<group>/).
files() { find "$WORK/xdg/data/godot/app_userdata/on_demand_shaders/shader_cache/$1" -name '*.cache' 2>/dev/null | wc -l; }

run_arm() {
	local arm=$1 log="$WORK/$1.log"
	rm -rf "$WORK/xdg"
	mkdir -p "$WORK/xdg/config" "$WORK/xdg/data" "$WORK/xdg/cache"
	XDG_CONFIG_HOME="$WORK/xdg/config" XDG_DATA_HOME="$WORK/xdg/data" XDG_CACHE_HOME="$WORK/xdg/cache" \
		timeout 120 xvfb-run -a -s "-screen 0 1280x720x24" "$GODOT" --path "$WORK" --rendering-driver vulkan --audio-driver Dummy \
		-s main.gd -- "$arm" > "$log" 2>&1
	local rc=$?
	if [[ $rc != 0 ]] || ! grep -q '^DONE' "$log" || grep -q 'SCRIPT ERROR\|SHADER ERROR' "$log"; then
		echo "FAIL $arm: the scene did not run (exit $rc)"
		grep -m5 'ERROR' "$log"
		fail=1
		return 1
	fi
}

want() { # name, shader, expected count (exact), or "+" for at least one
	local name=$1 shader=$2 want=$3 got
	got=$(files "$shader")
	if [[ "$want" == "+" ]]; then
		[[ $got -ge 1 ]] && echo "PASS $name: $shader has $got cache file(s)" || { echo "FAIL $name: $shader has none, expected some"; fail=1; }
	else
		[[ $got -eq $want ]] && echo "PASS $name: $shader has $got cache file(s)" || { echo "FAIL $name: $shader has $got, expected $want"; fail=1; }
	fi
}

if run_arm plain; then
	for s in AtmosphereShaderRD CloudsShaderRD CloudsComposeShaderRD GtaoShaderRD CameraFinishShaderRD CameraHistogramShaderRD \
		GpuDrivenCullShaderRD GpuDrivenHzbShaderRD VirtualGeometryCullShaderRD ParticleLightsShaderRD; do
		want plain "$s" 0
	done
	want plain TonemapShaderRD 1
fi
if run_arm features; then
	want features AtmosphereShaderRD +
	want features CloudsShaderRD +
	want features GtaoShaderRD +
	want features TonemapShaderRD 2
fi

[[ $fail == 0 ]] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $fail
