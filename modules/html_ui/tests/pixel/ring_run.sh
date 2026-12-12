#!/usr/bin/env bash
# The focus ring in forced colours against Chrome: Chrome shots (headless), our shots (a real window on Xvfb, Vulkan, the card), then
# look_ring_compare.py: every focusable has a ring, it is the palette's Highlight and 1-2 px wide, and it lies on Chrome's (a few
# pixels off at corners). Needs a free card (pb proc gpu-preflight). Exit status is the comparison's.
#
#   ring_run.sh [--binary <godot>] [--out <dir>]
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../../../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
out="${TMPDIR:-/tmp}/forced_ring.$$"
while [ $# -gt 0 ]; do
	case "$1" in
	--binary) shift; binary="$1" ;;
	--out) shift; out="$1" ;;
	*) echo "unknown option $1" >&2; exit 64 ;;
	esac
	shift
done
mkdir -p "$out"
export PULSE_SINK="${PULSE_SINK:-claude_silent}"
status=0
for scheme in light dark; do
	node "$here/look_ring_chrome.mjs" "$out" "$scheme"
	timeout 120 xvfb-run -a -s "-screen 0 1280x1024x24" "$binary" --path "$here" --rendering-driver vulkan --resolution 400x200 --audio-driver Dummy -s res://look_ring.gd -- "$out" "$scheme" > "$out/godot_$scheme.log" 2>&1
	# Chrome's own dark emulation is a different palette (a white 1px ring), so only our ring's colour is judged there.
	if [ "$scheme" = light ]; then
		python3 "$here/look_ring_compare.py" "$out" light --expect-highlight 55,0,110 || status=1
	else
		python3 "$here/look_ring_compare.py" "$out" dark --expect-highlight 26,235,255 || status=1
	fi
done
exit $status
