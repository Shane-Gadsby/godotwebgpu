#!/usr/bin/env bash
# Runs of 2D polygons on native OpenGL (tasks 943, 1140). Natively a polygon of more than 16 vertices joins a run only on a
# canvas that is kept from an earlier frame: uploading it every frame costs more than its draw call. Counts the canvas draw
# calls of 200 polygons, still and moving, and checks that runs and single polygons draw the same pixels. Needs only an
# editor, on a hidden display (~30 s).
#   webgpu_tests/gl_polygon_runs/native.sh [editor binary] [work dir]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${1:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
W="${2:-$(mktemp -d)}"
mkdir -p "$W/xdg"
rm -rf "$W/project"
cp -r "$HERE/project" "$W/project"
export XDG_CONFIG_HOME="$W/xdg/config" XDG_DATA_HOME="$W/xdg/data" XDG_CACHE_HOME="$W/xdg/cache"
fail=0

run() { # <log> <args...>
	local log="$1"
	shift
	xvfb-run -a -s "-screen 0 1280x720x24" timeout 120 "$GODOT" --path "$W/project" --rendering-method gl_compatibility \
		--audio-driver Dummy -- "$@" >"$log" 2>&1
}
draws() { # <name> <min> <max> <args...>
	local name="$1" min="$2" max="$3" value
	shift 3
	run "$W/$name.log" draws n=200 "$@"
	value="$(grep -o 'draws=[0-9]*' "$W/$name.log" | cut -d= -f2)"
	if [[ -n "$value" && "$value" -ge "$min" && "$value" -le "$max" ]]; then
		echo "PASS $name: $value draws ($min to $max)"
	else
		echo "FAIL $name: ${value:-no} draws ($min to $max), see $W/$name.log"
		fail=1
	fi
}
# 200 polygons in runs of 32 are 7 draws.
draws small-still 1 10 sides=6
draws small-moving 1 10 sides=6 move
draws large-still 1 10 sides=24
draws large-moving 200 210 sides=24 move

same() { # <name> <args...>: in runs and each on its own.
	local name="$1"
	shift
	run "$W/$name.log" "$@" "shot=$W/$name.png"
	run "$W/$name-split.log" "$@" split "shot=$W/$name-split.png"
	if [[ -s "$W/$name.png" ]] && cmp -s "$W/$name.png" "$W/$name-split.png"; then
		echo "PASS $name: the same picture in runs and one by one"
	else
		echo "FAIL $name: the pictures differ, see $W/$name.png"
		fail=1
	fi
}
same cases cases
same large n=200 sides=24 mode=vcol
exit $fail
