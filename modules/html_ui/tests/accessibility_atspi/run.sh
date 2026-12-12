#!/usr/bin/env bash
# AT-SPI test: a Godot window with an HtmlView on a private session bus and a private Xvfb, an AT-SPI listener (listen.py) that reads
# what the page announces and the caret and selection of its text fields, and Orca when it is installed. check.py judges the logs.
#
#   run.sh [--binary <godot>] [--out <dir>] [--no-orca] [--selftest]
#
# The editor needs AccessKit (a build without accesskit=no, bin/build_deps/accesskit) and the machine python3-gi with the Atspi typelib,
# dbus-run-session, Xvfb and xdotool (Xvfb has no window manager, so xdotool gives the window the input focus; AccessKit raises focus and
# caret events only in a focused window). Orca 46 is optional: its debug log (SPEECH OUTPUT lines) says what it would have spoken.
# Speech goes to the claude_silent sink (PULSE_SINK), never the speakers; without that sink Orca is not started. The software GL
# renderer is used, so no GPU is needed. About 50 seconds. Exit status is check.py's. Nothing outside --out is written.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../../../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
out="${TMPDIR:-/tmp}/accessibility_atspi.$$"
orca=1
selftest=0
while [ $# -gt 0 ]; do
	case "$1" in
	--binary) shift; binary="$1" ;;
	--out) shift; out="$1" ;;
	--no-orca) orca=0 ;;
	--selftest) selftest=1 ;;
	*) echo "unknown option $1" >&2; exit 64 ;;
	esac
	shift
done
for tool in dbus-run-session Xvfb xdotool python3; do
	command -v "$tool" > /dev/null || { echo "skip: $tool is not installed" >&2; exit 77; }
done
python3 -c 'import gi; gi.require_version("Atspi", "2.0")' 2> /dev/null || { echo "skip: python3-gi with gir1.2-atspi-2.0 is missing" >&2; exit 77; }
command -v orca > /dev/null || orca=0
export PULSE_SINK="${PULSE_SINK:-claude_silent}"
if [ "$orca" = 1 ] && ! pactl list short sinks 2> /dev/null | grep -q "[[:space:]]$PULSE_SINK[[:space:]]"; then
	echo "no $PULSE_SINK sink: Orca is not started, so nothing can be spoken aloud" >&2
	orca=0
fi
if [ "$selftest" = 1 ] && [ -f "$out/atspi.log" ]; then
	exec python3 "$here/check.py" "$out" --selftest
fi
rm -rf "$out"
mkdir -p "$out"
export here binary out orca
display_file="$out/display"
Xvfb -displayfd 7 -screen 0 1024x768x24 -nolisten tcp 7> "$display_file" > "$out/xvfb.log" 2>&1 &
xvfb_pid=$!
trap 'kill "$xvfb_pid" 2> /dev/null || true' EXIT
for _ in $(seq 50); do
	[ -s "$display_file" ] && break
	sleep 0.1
done
export DISPLAY=":$(head -1 "$display_file")"
dbus-run-session -- bash "$here/session.sh" 2> "$out/dbus.log"
if [ "$selftest" = 1 ]; then
	python3 "$here/check.py" "$out" --selftest
else
	python3 "$here/check.py" "$out"
fi
