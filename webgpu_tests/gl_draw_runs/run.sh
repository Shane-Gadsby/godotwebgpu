#!/usr/bin/env bash
# The Compatibility renderer draws runs of one mesh as one instanced draw (task 842): each case of project/main.gd is
# rendered with a shared mesh and with a copy per instance; pictures must match and draw calls show the merge.
# Usage: webgpu_tests/gl_draw_runs/run.sh [editor binary]. DRAW_RUNS_OUT=<dir> keeps the pictures. ~20 s under Xvfb.
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${1:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
[[ -x "$GODOT" ]] || { echo "run.sh: editor $GODOT not found"; exit 1; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp -r "$HERE/project" "$WORK/project"
mkdir -p "$WORK/data" "$WORK/config" "$WORK/cache"
export XDG_DATA_HOME="$WORK/data" XDG_CONFIG_HOME="$WORK/config" XDG_CACHE_HOME="$WORK/cache"
xvfb-run -a -s "-screen 0 1280x720x24" "$GODOT" --path "$WORK/project" --rendering-method gl_compatibility \
	--rendering-driver opengl3 --audio-driver Dummy --resolution 640x360 2>&1 | tee "$WORK/log"
status=${PIPESTATUS[0]}
if ! grep -q '^RESULT: 0 of' "$WORK/log" || grep -qE 'SHADER ERROR|^ERROR' "$WORK/log"; then
	echo "gl_draw_runs: FAILED"
	exit 1
fi
exit "$status"
