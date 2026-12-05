#!/usr/bin/env bash
# Two-sided trimeshes on Box3D (ConcavePolygonShape3D.backface_collision, TASKS §2.23): rays, a falling ball and a
# CharacterBody3D inside a closed trimesh room, run on Box3D, Jolt and GodotPhysics3D. Box3D must match the other two.
# Usage: run.sh [godot binary]   (default bin/godot.linuxbsd.editor.x86_64)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
OUT="$WORK/results.txt"

for engine in "Box3D Physics" "Jolt Physics" "GodotPhysics3D"; do
	dir="$WORK/${engine// /_}"
	mkdir -p "$dir"
	cp "$HERE/trimesh.gd" "$HERE/character.gd" "$dir/"
	printf 'config_version=5\n[application]\nconfig/name="box3d_backface"\n[physics]\n3d/physics_engine="%s"\n' "$engine" > "$dir/project.godot"
	for script in trimesh.gd character.gd; do
		timeout 300 "$GODOT" --headless --path "$dir" -s "$script" 2>&1 | grep '^RESULT' | tee -a "$OUT"
	done
done

fail=0
check() { # <description> <grep pattern that must match>
	if grep -qE "$2" "$OUT"; then echo "PASS $1"; else echo "FAIL $1"; fail=1; fi
}
for case_name in identity offset_shape mirrored_shape; do
	check "Box3D rays from inside hit two-sided walls ($case_name)" "^RESULT Box3D Physics backface=true $case_name rays_inside=20000/20000 rays_outside=20000/20000"
	check "Box3D rays from inside pass one-sided walls ($case_name)" "^RESULT Box3D Physics backface=false $case_name rays_inside=0/20000 rays_outside=20000/20000"
done
check "Box3D ball rests on a two-sided floor seen from behind" "^RESULT Box3D Physics backface=true ball_inside_room y=-4\.(4|5)"
check "Box3D character stands and stops at the wall inside a two-sided room" "^RESULT Box3D Physics backface=true char pos=\(4\.5, -4\.0, 0\.0\) frames_on_floor=127"
check "Box3D ball lands on a tessellated floor" "^RESULT Box3D Physics backface=true drop_on_floor y=0\.5"
# Two-sided floors must not add edge bumps: the rolling ball moves the same with the flag on and off.
on="$(grep '^RESULT Box3D Physics backface=true roll_floor' "$OUT" | cut -d' ' -f5-)"
off="$(grep '^RESULT Box3D Physics backface=false roll_floor' "$OUT" | cut -d' ' -f5-)"
if [[ -n "$on" && "$on" == "$off" ]]; then echo "PASS Box3D rolling ball is unchanged by backface_collision"; else echo "FAIL Box3D rolling ball differs: on='$on' off='$off'"; fail=1; fi
exit $fail
