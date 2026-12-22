#!/usr/bin/env bash
# The handles of a shaped PointLight2D in the 2D editor (board task 540): real mouse drags of the radius, cone angles, rectangle
# size and fade, line length and width, each undone and redone, a right click to cancel, and no handles on a textured light.
# Windowed editor under Xvfb on a scratch copy. EDITOR_BIN overrides the editor. SHOTS=<dir> saves a screenshot per drag.
# VIDEO=<file.mp4> records the drags, slowed down (H.264, 1280 x 800, from a 1600 x 1000 display); GIZMO_ONLY=polygon limits
# the run (and so the clip) to the polygon light's handles.
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$HERE/../../webgpu_tests/lib/silent.sh"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
# The editor's own settings stay out of the run, and the run out of them.
export XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" XDG_CACHE_HOME="$WORK/cache"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME"
cp -r "$HERE/project" "$WORK/project"
"$EDITOR" --headless --path "$WORK/project" --import >/dev/null 2>&1 || true
[[ -n "${SHOTS:-}" ]] && mkdir -p "$SHOTS" && SHOTS="$(cd "$SHOTS" && pwd)"
export GIZMO_SHOTS="${SHOTS:-}"
if [[ -n "${VIDEO:-}" ]]; then
	export GIZMO_SLOW=1 EDITOR WORK GIZMO_ONLY
	# ffmpeg grabs the hidden display from inside it, and is stopped with SIGINT so the file has its index.
	timeout 600 xvfb-run -a -s "-screen 0 1600x1000x24" bash -c '
		ffmpeg -loglevel error -y -f x11grab -framerate 15 -video_size 1600x1000 -i "$DISPLAY" -vf scale=1280:800 -c:v libx264 -pix_fmt yuv420p -movflags +faststart "$WORK/clip.mp4" &
		FF=$!
		sleep 2
		"$EDITOR" --editor --path "$WORK/project" --resolution 1600x1000 --position 0,0 --rendering-driver opengl3 2>&1 | grep -E "\[GIZMO-TEST\]|SCRIPT ERROR|ERROR:"
		status=${PIPESTATUS[0]}
		kill -INT $FF; wait $FF
		exit $status'
	status=$?
	cp "$WORK/clip.mp4" "$VIDEO"
	exit $status
fi
timeout 300 xvfb-run -a -s "-screen 0 1600x1000x24" "$EDITOR" --editor --path "$WORK/project" --resolution 1600x1000 --position 0,0 --rendering-driver opengl3 2>&1 | grep -E "\[GIZMO-TEST\]|SCRIPT ERROR|ERROR:" | tee "$WORK/log.txt"
status="${PIPESTATUS[0]}"
# The test plugin quits the editor with its failure count: a plugin that did not load (a parse error) must not pass as a clean run.
if ! grep -q "\[GIZMO-TEST\] failures 0" "$WORK/log.txt"; then echo "[GIZMO-TEST] FAIL no clean 'failures 0' line: the plugin did not run to its end"; status=1; fi
exit "$status"
