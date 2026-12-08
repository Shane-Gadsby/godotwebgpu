#!/usr/bin/env bash
# HeightmapTerrain3D (TASKS.md 2.82), native Vulkan Forward+ on a real GPU.
#
#   run.sh [godot binary]            unit tests, collision, ring cracks, LOD pops (about 5 minutes)
#   run.sh [godot binary] bench      GPU cost per quality level (p10 of the measured render time) and a no-terrain baseline
#   run.sh [godot binary] shots      screenshots (low and high altitude, ground, clipmap wireframe) into $OUT
#   run.sh [godot binary] video      a 10 second fly-over at 250 m/s, 105 degree field of view, into $OUT/fly.avi
#
# The scene is webgpu_tests/terrain/project/main.gd: a 2049 x 2049 heightmap of noise at 4 m a texel (8 km square, 700 m
# of relief), four layers painted by their height and slope rules, flown along a Lissajous path 40 m above the ground.
# Cracks: a magenta background, and any magenta pixel below the skyline of a frame is a gap in the surface; the check
# is shown to fail (559 pixels) when the geometry morph is switched off. Pops: the same view either side of a ring
# snap against a control that moves as far without crossing one. Run under xvfb-run so no window opens on the desktop.
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.dev.x86_64}"
MODE="${2:-all}"
OUT="${OUT:-$(mktemp -d)}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp "$HERE"/project/* "$WORK/"
mkdir -p "$OUT"
[[ "$GODOT" == /* ]] || GODOT="$PWD/$GODOT"

"$GODOT" --headless --path "$WORK" -s gen.gd > /dev/null 2>&1
run() { # <extra godot flags> -- <script args>
	xvfb-run -a -s "-screen 0 1920x1080x24" "$GODOT" --path "$WORK" --rendering-driver vulkan "$@" 2>&1
}
fail=0
check() { if [[ "$2" == "ok" ]]; then echo "PASS $1"; else echo "FAIL $1"; fail=1; fi; }

if [[ "$MODE" == all ]]; then
	"$GODOT" --headless --test --test-case="*HeightmapTerrain3D*" | tail -3
	for engine in "Box3D Physics" "Jolt Physics" "GodotPhysics3D"; do
		cp "$HERE/project/project.godot" "$WORK/project.godot"
		printf '\n[physics]\n3d/physics_engine="%s"\n' "$engine" >> "$WORK/project.godot"
		line="$("$GODOT" --headless --path "$WORK" -- --mode collide 2>&1 | grep '^COLLIDE')"
		echo "$line"
		err="$(sed -E 's/.*worst_error_m=([0-9.e-]+) .*/\1/' <<< "$line")"
		check "rays hit the collision where get_height_at says ($engine)" "$(awk -v e="$err" 'BEGIN{print (e < 0.01) ? "ok" : "bad"}')"
	done
	cp "$HERE/project/project.godot" "$WORK/project.godot"
	for q in 0 1 2 3; do
		total="$(run -- --mode cracks --quality $q --frames 300 | sed -nE 's/^CRACKS total=([0-9]+).*/\1/p')"
		echo "cracks quality $q: $total pixels"
		# A lone pixel at a thin spire's tip is anti-aliasing, a real gap is hundreds.
		check "no ring cracks at quality $q" "$(awk -v t="$total" 'BEGIN{print (t < 10) ? "ok" : "bad"}')"
	done
	run -- --mode pop --quality 1 --kmax 4 | grep '^POP'
fi
[[ "$MODE" == bench ]] && run -- --mode bench --quality 0 --frames 800 | grep '^RESULT'
[[ "$MODE" == shots ]] && { run -- --mode shots --quality 3 --out "$OUT" | grep saved; echo "shots in $OUT"; }
[[ "$MODE" == video ]] && { run --write-movie "$OUT/fly.avi" --fixed-fps 60 -- --mode video --quality 3 --speed 250 --fov 105 --frames 600 > /dev/null; echo "$OUT/fly.avi"; }
exit $fail
