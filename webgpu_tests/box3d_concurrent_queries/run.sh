#!/usr/bin/env bash
# Physics queries from several threads while Box3D has shape rebuilds pending (queries.gd), on Box3D, Jolt and
# GodotPhysics3D. A crash, or a frame where a ray misses, fails. Five runs each: the race needs the threads to overlap.
# Usage: run.sh [godot binary]   (default bin/godot.linuxbsd.editor.x86_64)
set -uo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
fail=0
for engine in "Box3D Physics" "Jolt Physics" "GodotPhysics3D"; do
	dir="$WORK/${engine// /_}"
	mkdir -p "$dir"
	cp "$HERE/queries.gd" "$dir/"
	printf 'config_version=5\n[application]\nconfig/name="box3d_concurrent_queries"\n[physics]\n3d/physics_engine="%s"\n' "$engine" > "$dir/project.godot"
	engine_fail=0
	for run in 1 2 3 4 5; do
		out="$(PULSE_SINK=claude_silent timeout 300 "$GODOT" --headless --path "$dir" -s queries.gd 2>&1)"
		rc=$?
		results="$(grep '^RESULT' <<< "$out")"
		if [ $rc -ne 0 ] || [ "$results" != "RESULT done frames=120" ]; then
			echo "FAIL $engine run $run (exit $rc): $(head -3 <<< "$results" | tr '\n' ' ')"
			engine_fail=1
			fail=1
		fi
	done
	[ $engine_fail -eq 0 ] && echo "PASS $engine: 5 runs, 120 frames of 8 threads x 400 rays with shape changes pending"
done
exit $fail
