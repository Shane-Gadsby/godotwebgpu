#!/usr/bin/env bash
# Task 630: the counters and timings behind the five larger html_ui ideas. run.sh <mode> [out file] [extra godot arguments]
#   modes: a (boxes that come and go), b (many views), d (idle views), e (counters), kit (the kit's screens)
# Copies the kit's demo project to a scratch folder, runs probe630.gd in it and keeps the `P630 {json}` lines.
#   NATIVE=1 runs in a window on a hidden display (Vulkan); the default is --headless (counts only: the dummy renderer draws nothing).
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
G="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
MODE="${1:?mode}"
OUT="${2:-/dev/stdout}"
shift 2 2>/dev/null || shift $#
W="${WORK:-$(mktemp -d)}"
mkdir -p "$W"
if [ ! -d "$W/ui_kit" ]; then
	cp -r "$ROOT/modules/html_ui/kits/game_ui/." "$W/"
	rm -rf "$W/tests/golden"
fi
cp "$HERE/probe630.gd" "$W/probe630.gd"
export XDG_CONFIG_HOME="$W/xdg" XDG_DATA_HOME="$W/xdg" XDG_CACHE_HOME="$W/xdg" PULSE_SINK=claude_silent
[ -d "$W/.godot" ] || "$G" --headless --path "$W" --import >/dev/null 2>&1
if [ "${NATIVE:-0}" = 1 ]; then
	xvfb-run -a -s "-screen 0 1920x1080x24" "$G" --path "$W" --resolution 1280x720 --rendering-driver vulkan -s res://probe630.gd "$@" -- --mode="$MODE" 2>&1 | grep -E "^P630|ERROR|SCRIPT" > "$OUT"
else
	"$G" --headless --path "$W" -s res://probe630.gd "$@" -- --mode="$MODE" 2>&1 | grep -E "^P630|ERROR|SCRIPT" > "$OUT"
fi
