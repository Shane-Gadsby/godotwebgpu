#!/usr/bin/env bash
# Canvas groups on the Compatibility renderer (task 901): groups apart from each other share one pass into the back
# buffer, which clears their own area and not a screen for each. Exports ./project from a WebGL 2 template, loads it in
# real-GPU Chrome on a hidden display and counts the framebuffer changes, clears and copies a frame; then draws the
# same scenes natively (OpenGL 3) with and without GODOT_NO_CANVAS_GROUP_RUNS=1, which must give identical pictures.
#   webgpu_tests/gl_canvas_groups/run.sh <webgl template zip> <work dir> [editor binary] [--counts-only]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
mkdir -p "$W"
W="$(realpath "$W")"
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
FAILED=0
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site" --out "$W" "$@" || FAILED=1
[[ "$*" == *--counts-only* ]] && exit $FAILED

mkdir -p "$W/native" "$W/xdg"
rm -rf "$W/native/project"
cp -r "$HERE/project" "$W/native/project"
export XDG_CONFIG_HOME="$W/xdg/config" XDG_DATA_HOME="$W/xdg/data" XDG_CACHE_HOME="$W/xdg/cache"
timeout 120 "$EDITOR" --headless --path "$W/native/project" --import >"$W/native/import.log" 2>&1
for q in "cases=1" "n=10" "n=50" "n=10 overlap=1" "html=1"; do
	name="${q//[ =]/_}"
	for side in runs single; do
		off=""
		[[ $side == single ]] && off=1
		GODOT_NO_CANVAS_GROUP_RUNS="$off" timeout 120 xvfb-run -a -s "-screen 0 1280x720x24" "$EDITOR" --path "$W/native/project" \
			--rendering-driver opengl3 --audio-driver Dummy --resolution 640x360 -- $q shot="$W/native/$name.$side.png" \
			>"$W/native/$name.$side.log" 2>&1
		[[ -f "$W/native/$name.$side.png" ]] || { echo "FAIL native $q ($side): no picture"; tail -5 "$W/native/$name.$side.log"; FAILED=1; }
	done
	if cmp -s "$W/native/$name.runs.png" "$W/native/$name.single.png"; then
		echo "ok   native $q: the same picture with and without runs"
	else
		echo "FAIL native $q: the picture differs with runs"
		FAILED=1
	fi
done
exit $FAILED
