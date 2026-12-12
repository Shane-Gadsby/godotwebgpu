#!/usr/bin/env bash
# The debugger tab's Styles and Computed panes, undo and redo through the editor's own undo manager, and the game against the file:
# a windowed editor and its running game on a hidden display (Xvfb), driven by project/addons/devtools_driver. Prints
# "[DEVTOOLS-TEST] PASS|FAIL ..." per check and exits with the number that failed. Runs on a scratch copy of project/.
#
#   run.sh [editor binary]        PACE=3 slows it down and shows a pointer; RECORD=out.mp4 records the display (H.264);
#                                 SHOTS=<dir> saves a screenshot at each stage the driver names; KEEP=1 keeps the scratch copy.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../../../webgpu_tests/lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
EDITOR="${1:-${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}}"
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
WORK="$(mktemp -d)"
trap '[[ -z "${KEEP:-}" ]] && rm -rf "$WORK"' EXIT
cp -r "$HERE/project" "$WORK/project"
# One display for the editor (left) and the game (right), as wide as both.
export DEVTOOLS_TEST=1 DEVTOOLS_PACE="${PACE:-}" HERE WORK EDITOR RECORD="${RECORD:-}"
timeout "${TIMEOUT:-420}" xvfb-run -a -s "-screen 0 2860x1100x24" bash -c '
	if [[ -n "$RECORD" ]]; then
		ffmpeg -loglevel error -y -f x11grab -framerate 25 -video_size 2860x1100 -i "$DISPLAY" -c:v libx264 -preset ultrafast -pix_fmt yuv420p "$RECORD" &
		FF=$!
	fi
	"$EDITOR" --editor --path "$WORK/project" --windowed --resolution 1900x1100 --position 0,0 > "$WORK/editor.log" 2>&1 &
	EP=$!
	# Put the game window beside the editor once it exists.
	for i in $(seq 1 120); do
		if grep -q "GAME_UP" "$WORK/editor.log" 2>/dev/null; then break; fi
		W=$(xdotool search --name "(DEBUG)" 2>/dev/null | head -1)
		[[ -n "$W" ]] && xdotool windowmove "$W" 1900 0
		sleep 1
	done
	W=$(xdotool search --name "(DEBUG)" 2>/dev/null | head -1)
	[[ -n "$W" ]] && xdotool windowmove "$W" 1900 0
	wait $EP
	[[ -n "${FF:-}" ]] && { kill -INT $FF; wait $FF; }
'
grep -E "\[DEVTOOLS-TEST\]|SCRIPT ERROR|Parse Error" "$WORK/editor.log"
if ! grep -q "SUMMARY" "$WORK/editor.log"; then
	echo "FAIL the driver never finished (KEEP=1 keeps $WORK/editor.log)"
	exit 1
fi
grep -q "FAIL " <(grep "\[DEVTOOLS-TEST\]" "$WORK/editor.log") && exit 1
exit 0
