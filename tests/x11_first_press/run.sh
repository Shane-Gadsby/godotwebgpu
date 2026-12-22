#!/usr/bin/env bash
# The first mouse press in a window on X11 with no window manager (Xvfb, a kiosk): the click gives the window the keyboard focus, which X
# reports as a focus out and a focus in, and the press in progress must live through it. Real presses by xdotool on a Button and on a
# draggable element of a page, a fresh process each; the first of each must work. About 10 seconds. run.sh [editor binary]
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
if [ "${1:-}" != "--inner" ]; then
	source "$HERE/../../webgpu_tests/lib/silent.sh"
	EDITOR="${1:-${EDITOR_BIN:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}}"
	for tool in xvfb-run xdotool; do
		command -v "$tool" >/dev/null || { echo "SKIP -- $tool not installed"; exit 2; }
	done
	WORK="$(mktemp -d)"
	trap 'rm -rf "$WORK"' EXIT
	cp -r "$HERE/project" "$WORK/project"
	mkdir "$WORK/xdg"
	export XDG_CONFIG_HOME="$WORK/xdg" XDG_DATA_HOME="$WORK/xdg" XDG_CACHE_HOME="$WORK/xdg"
	status=0
	for what in click drag; do
		env -u WAYLAND_DISPLAY xvfb-run -a -s "-screen 0 800x600x24" "$HERE/run.sh" --inner "$(realpath "$EDITOR")" "$WORK" "$what" || status=1
	done
	exit $status
fi

EDITOR="$2" WORK="$3" what="$4" LOG="$3/$4.log"
stdbuf -oL "$EDITOR" --path "$WORK/project" --rendering-driver opengl3 --audio-driver Dummy --position 0,0 >"$LOG" 2>&1 &
PID=$!
for _ in $(seq 80); do
	grep -q "\[FP\] ready" "$LOG" && break
	sleep 0.25
done
sleep 0.7
if [ "$what" = click ]; then
	want="down pressed"
	xdotool mousemove 400 80 sleep 0.3 mousedown 1 sleep 0.2 mouseup 1 sleep 0.4
else
	want="dragstart dragend"
	xdotool mousemove 150 180 sleep 0.3 mousedown 1 sleep 0.2 mousemove_relative 30 10 sleep 0.1 mousemove_relative 30 10 sleep 0.1 mouseup 1 sleep 0.4
fi
kill "$PID" 2>/dev/null
wait "$PID" 2>/dev/null
got="$(grep -oP '\[FP\] \K(?!ready).*' "$LOG" | tr '\n' ' ' | sed 's/ $//')"
if [ "$got" = "$want" ]; then
	echo "PASS first $what: $got"
else
	echo "FAIL first $what: wanted '$want', got '$got'"
	exit 1
fi
