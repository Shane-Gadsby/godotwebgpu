#!/usr/bin/env bash
# Shape and point queries with fewer results asked for than there are bodies of different types (board task 1173), on
# Box3D, Jolt and GodotPhysics3D. Box3D wrote past the results and stopped the editor.
# Usage: run.sh [godot binary]   (default bin/godot.linuxbsd.editor.x86_64)
set -euo pipefail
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
	cp "$HERE/limits.gd" "$dir/"
	printf 'config_version=5\n[application]\nconfig/name="box3d_query_limits"\n[physics]\n3d/physics_engine="%s"\n' "$engine" > "$dir/project.godot"
	timeout 120 "$GODOT" --headless --path "$dir" -s limits.gd > "$dir/log.txt" 2>&1 || true
	want="$(for most in 1 2 3 5 32; do
		got=$((most < 6 ? most : 6))
		echo "RESULT $engine intersect_shape max=$most got=$got"
		echo "RESULT $engine intersect_point max=$most got=$got"
	done
	echo "RESULT $engine ray_from_inside hits=1000"
	echo "RESULT $engine DONE")"
	if [[ "$(grep '^RESULT' "$dir/log.txt")" == "$want" ]]; then
		echo "PASS $engine"
	else
		echo "FAIL $engine:"
		diff <(echo "$want") <(grep '^RESULT' "$dir/log.txt") || true
		grep -E 'ERROR|FATAL|out of bounds|crash' "$dir/log.txt" | head -5 || true
		fail=1
	fi
done
exit $fail
