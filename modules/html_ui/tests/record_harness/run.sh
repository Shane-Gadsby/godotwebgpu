#!/usr/bin/env bash
# The HTML UI tab's Record button, end to end (task 664): a windowed editor and its running game on a hidden display (Xvfb), driven by
# project/addons/record_driver. It presses Record, acts in the game with real X input (xdotool), presses Record again, and checks that a
# script was written to res://tests/recordings/, opened, and replays green with HtmlUITester (and red on a page that has changed).
# Prints "[RECORD-TEST] PASS|FAIL ..." per check and exits with 1 if any failed. Runs on a scratch copy of project/.
#
#   run.sh [editor binary]        SHOTS=<dir> saves screenshots of the tab (recording, typed, written); KEEP=1 keeps the scratch copy.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../../../webgpu_tests/lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
EDITOR="${1:-${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}}"
for tool in xvfb-run xdotool; do
	command -v "$tool" >/dev/null || { echo "SKIP -- $tool not installed"; exit 2; }
done
unset WAYLAND_DISPLAY
WORK="$(mktemp -d)"
trap '[[ -z "${KEEP:-}" ]] && rm -rf "$WORK"' EXIT
cp -r "$HERE/project" "$WORK/project"
mkdir -p "$WORK/xdg"/{config,data,cache}
export XDG_CONFIG_HOME="$WORK/xdg/config" XDG_DATA_HOME="$WORK/xdg/data" XDG_CACHE_HOME="$WORK/xdg/cache"
"$EDITOR" --headless --path "$WORK/project" --import >/dev/null 2>&1 || true
export RECORD_TEST=1 SHOTS="${SHOTS:-}" WORK EDITOR
# One display for the editor (left) and the game (right).
timeout "${TIMEOUT:-300}" xvfb-run -a -s "-screen 0 2600x1000x24" bash -c '
	"$EDITOR" --editor --path "$WORK/project" --windowed --resolution 1900x1000 --position 0,0 > "$WORK/editor.log" 2>&1 &
	EP=$!
	for i in $(seq 1 120); do
		grep -q "GAME_UP" "$WORK/editor.log" 2>/dev/null && break
		W=$(xdotool search --name "(DEBUG)" 2>/dev/null | head -1)
		[[ -n "$W" ]] && xdotool windowmove "$W" 1900 0
		sleep 1
	done
	W=$(xdotool search --name "(DEBUG)" 2>/dev/null | head -1)
	[[ -n "$W" ]] && xdotool windowmove "$W" 1900 0
	wait $EP
'
grep -E "\[RECORD-TEST\]|SCRIPT ERROR|Parse Error" "$WORK/editor.log"
if ! grep -q "SUMMARY" "$WORK/editor.log"; then
	echo "FAIL the driver never finished (KEEP=1 keeps $WORK/editor.log)"
	[[ -n "${KEEP:-}" ]] && echo "log: $WORK/editor.log"
	exit 1
fi
grep -q "\[RECORD-TEST\] FAIL " "$WORK/editor.log" && exit 1
exit 0
