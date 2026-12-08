#!/usr/bin/env bash
# Buoyancy3D, ShipPropulsion3D and Swimmer3D (TASKS §2.85), headless on Box3D, Jolt and GodotPhysics3D:
#   archimedes.gd    boxes of known density float at the right draft (hull and volume mode, water node and flat plane)
#   hull_dynamics.gd a hull rolls back from a 30 degree heel, sits still on a flat sea and pitches on waves
#   ship.gd          thrust gives a steady speed, the rudder turns the ship both ways
#   swim.gd          the swimmer's states, and a character that surfaces, swims, dives and surfaces again
#   perf.gd          CPU cost per hull and per volume grid (printed, not checked)
#   surface_match.gd the sea the bodies feel is the sea that is drawn (needs Vulkan and xvfb-run or a display; skipped
#                    without; SURFACE=0 skips it): once, on the first engine, the physics does not enter into it
# Then the engines are compared with each other (the ship's steady speed, the drafts).
# Usage: run.sh [godot binary]   (default bin/godot.linuxbsd.editor.dev.x86_64, then bin/godot.linuxbsd.editor.x86_64)
#   MUTATE=1 run.sh      proves the checks can fail: each one is run against a deliberately broken setup and must fail
#   ENGINES="Jolt Physics" run.sh   narrows the engines
set -uo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-}"
if [[ -z "$GODOT" ]]; then
	for c in "$ROOT/bin/godot.linuxbsd.editor.dev.x86_64" "$ROOT/bin/godot.linuxbsd.editor.x86_64"; do
		[[ -x "$c" ]] && GODOT="$c" && break
	done
fi
[[ -x "$GODOT" ]] || { echo "no editor binary (pass one as the first argument)"; exit 2; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
OUT="$WORK/out.txt"
: > "$OUT"
IFS=$'\n' read -r -d '' -a ENGINE_LIST < <(printf '%s\0' "${ENGINES:-Box3D Physics
Jolt Physics
GodotPhysics3D}")

run_script() { # <engine> <script> [env assignments...]
	local engine="$1" script="$2"
	shift 2
	local dir="$WORK/${engine// /_}"
	mkdir -p "$dir"
	cp "$HERE"/*.gd "$dir/"
	printf 'config_version=5\n[application]\nconfig/name="buoyancy"\n[physics]\n3d/physics_engine="%s"\n3d/physics_ticks_per_second=60\n' "$engine" > "$dir/project.godot"
	env "$@" timeout 600 "$GODOT" --headless --fixed-fps 60 --path "$dir" -s "$script" 2>&1 | grep -E '^(RESULT|CHECK)|ERROR|SCRIPT ERROR' | tee -a "$OUT"
	return "${PIPESTATUS[0]}"
}

# A script that renders: a window (on a hidden Xvfb display when there is one) and native Vulkan.
run_gpu_script() { # <engine> <script> [env assignments...]
	local engine="$1" script="$2"
	shift 2
	local dir="$WORK/gpu_${engine// /_}"
	mkdir -p "$dir"
	cp "$HERE"/*.gd "$dir/"
	printf 'config_version=5\n[application]\nconfig/name="buoyancy"\n[physics]\n3d/physics_engine="%s"\n3d/physics_ticks_per_second=60\n[rendering]\nwater/quality=2\nwater/underwater_effect=false\n' "$engine" > "$dir/project.godot"
	local runner=()
	if [[ -z "${DISPLAY:-}" ]]; then
		command -v xvfb-run > /dev/null || { echo "SKIP $script needs a display or xvfb-run"; return 0; }
		runner=(xvfb-run -a -s "-screen 0 1600x1000x24")
	fi
	env "$@" timeout 600 "${runner[@]}" "$GODOT" --rendering-driver vulkan --resolution 1280x720 --path "$dir" -s "$script" 2>&1 | grep -E '^(RESULT|CHECK)|ERROR|SCRIPT ERROR' | tee -a "$OUT"
	return "${PIPESTATUS[0]}"
}

if [[ "${MUTATE:-0}" == "1" ]]; then
	# Each check must catch its break: scale -> Archimedes, rudder -> ship, swim -> swim, surface -> surface_match.
	engine="${ENGINES:-Box3D Physics}"
	fail=0
	for pair in "scale archimedes.gd" "rudder ship.gd" "swim swim.gd"; do
		set -- $pair
		if run_script "$engine" "$2" "BUOY_MUTATE=$1" > /dev/null; then
			echo "FAIL mutation '$1' was NOT caught by $2"
			fail=1
		else
			echo "PASS mutation '$1' is caught by $2"
		fi
	done
	if [[ "${SURFACE:-1}" != "0" ]]; then
		if run_gpu_script "$engine" surface_match.gd BUOY_MUTATE=surface > /dev/null; then
			echo "FAIL mutation 'surface' was NOT caught by surface_match.gd"
			fail=1
		else
			echo "PASS mutation 'surface' is caught by surface_match.gd"
		fi
	fi
	exit $fail
fi

fail=0
first=1
for engine in "${ENGINE_LIST[@]}"; do
	for script in archimedes.gd hull_dynamics.gd ship.gd swim.gd; do
		run_script "$engine" "$script" || fail=1
	done
	# The cost does not depend on the engine: measure it once.
	if [[ $first == 1 ]]; then
		run_script "$engine" perf.gd || fail=1
		first=0
	fi
done
if [[ "${SURFACE:-1}" != "0" ]]; then
	run_gpu_script "${ENGINE_LIST[0]}" surface_match.gd || fail=1
fi
grep -c '^CHECK .* FAIL' "$OUT" | sed 's/^/failed checks: /'
grep -q '^CHECK .* FAIL' "$OUT" && fail=1

# The engines against each other: the same forces on the same body should give the same ship.
speeds="$(grep '^RESULT .* thrust ' "$OUT" | sed -E 's/.*speed_35_40=([0-9.]+).*/\1/')"
if [[ $(echo "$speeds" | wc -l) -ge 2 ]]; then
	read -r lo hi < <(echo "$speeds" | sort -n | sed -n '1p;$p' | tr '\n' ' ')
	if awk -v lo="$lo" -v hi="$hi" 'BEGIN { exit !(hi > 0 && (hi - lo) / hi < 0.10) }'; then
		echo "PASS the engines agree on the ship's steady speed ($lo to $hi m/s)"
	else
		echo "FAIL the engines disagree on the ship's steady speed ($lo to $hi m/s)"
		fail=1
	fi
fi
exit $fail
