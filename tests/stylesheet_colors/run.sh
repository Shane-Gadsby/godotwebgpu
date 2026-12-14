#!/usr/bin/env bash
# Stylesheet colours test: opens the colour picker of an inspector Color property in a windowed editor under Xvfb and
# picks the project's stylesheet variables (a filter, a tooltip, the context menu), then the same on the UI screen's
# Styles pane (where a pick writes var(--name)). Runs on a scratch copy.
#   OUT=<folder>  screenshots there (needs ImageMagick's import and xdotool)
#   VIDEO=<file>  also a clip of the run (ffmpeg x11grab, H.264), paused between steps
# EDITOR_BIN overrides the editor.
set -uo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../webgpu_tests/lib/silent.sh"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp -r "$ROOT/tests/stylesheet_colors/project" "$WORK/project"
"$EDITOR" --headless --path "$WORK/project" --import >/dev/null 2>&1 || true
export SC_OUT="${OUT:-}"
[ -n "$SC_OUT" ] && mkdir -p "$SC_OUT"
export SC_SLOW=0
[ -n "${VIDEO:-}" ] && SC_SLOW=1
export WORK EDITOR VIDEO EDITOR_ARGS
timeout 300 xvfb-run -a -s "-screen 0 1920x1080x24" bash -c '
	if [ -n "${VIDEO:-}" ]; then
		ffmpeg -loglevel error -y -f x11grab -framerate 25 -video_size 1920x1080 -i "$DISPLAY" -c:v libx264 -pix_fmt yuv420p -preset veryfast -crf 24 -movflags +frag_keyframe+empty_moov "$VIDEO" &
		FF=$!
	fi
	"$EDITOR" --editor --path "$WORK/project" --rendering-driver opengl3 ${EDITOR_ARGS:-} --position 0,0 --resolution 1920x1080 2>&1 | grep -E "\[SC-TEST\]|SCRIPT ERROR|ERROR:|WARNING:|could not be loaded"
	RC=${PIPESTATUS[0]}
	[ -n "${FF:-}" ] && { kill -INT $FF; wait $FF 2>/dev/null; }
	exit $RC'
