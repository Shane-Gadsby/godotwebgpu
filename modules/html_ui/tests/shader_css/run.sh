#!/usr/bin/env bash
# Shaders in CSS, pictures: renders every fixture in a real window (Vulkan, Forward+, under Xvfb) and compares it with golden/<name>.png.
#
#   run.sh [--binary <godot>] [--update | --update --all] [--rendering-method <forward_plus|mobile|gl_compatibility>] [fixture ...]
#
# There is no Chrome twin for a Godot shader: the goldens are this tree's own pictures, looked at by eye when they were made
# (README.md). --update writes the pictures of this run as the new goldens (look at them first): only the named fixtures' pictures, so a
# golden nobody looked at cannot be replaced by accident. A bare --update (every fixture) refuses without --all, and the
# pictures of an earlier run left in results/ are never copied (the run deletes what it is about to redraw). Run `pb proc godot-native-window` and
# `pb proc gpu-preflight` first; a black shot is the card's frames not reaching Xvfb (pb proc black-frame-check). Exit status 1 when a
# fixture is off its golden, or has no picture.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../../../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
method=forward_plus
driver=vulkan
update=0
all=0
fixtures=()
while [ $# -gt 0 ]; do
	case "$1" in
	--binary) shift; binary="$1" ;;
	--update) update=1 ;;
	--all) all=1 ;;
	--rendering-method) shift; method="$1" ;;
	--*) echo "unknown option $1" >&2; exit 64 ;;
	*) fixtures+=("${1%.html}") ;;
	esac
	shift
done
[ "$method" = gl_compatibility ] && driver=opengl3
[ -x "$binary" ] || { echo "Godot binary not found or not executable: $binary" >&2; exit 66; }
out="$here/results/$method"
mkdir -p "$out"
if [ "$update" = 1 ] && [ ${#fixtures[@]} -eq 0 ]; then
	[ "$all" = 1 ] || { echo "--update with no fixture names would replace every golden: name the fixtures, or add --all" >&2; exit 64; }
fi
for f in ${fixtures[@]+"${fixtures[@]}"}; do rm -f "$out/$f.png"; done
[ ${#fixtures[@]} -eq 0 ] && rm -f "$out"/*.png
silent=/mnt/109313D2109313D2/applications/silent-audio/silent-audio.sh
# The wrapper needs a PulseAudio server; a build-queue job has none (PULSE_SERVER=unix:/nonexistent), so run without it there (task 768).
{ [ -x "$silent" ] && pactl info >/dev/null 2>&1; } || silent=""
log="$here/results/$method.log"
$silent xvfb-run -a -s "-screen 0 800x600x24" timeout 300 "$binary" --path "$here" --rendering-driver "$driver" --rendering-method "$method" \
	-s res://shot.gd -- --out "$out" ${fixtures[@]+"${fixtures[@]}"} 2>&1 | tee "$log" | grep -E "^  |shot:|SHADER ERROR|ERROR" || true
if grep -q "SHADER ERROR" "$log"; then echo "a shader did not compile (see $log)" >&2; fi
if [ "$update" = 1 ]; then
	# Only what this run drew: a results/ left over from an earlier run (other fixtures, other code) is never copied.
	if [ ${#fixtures[@]} -eq 0 ]; then
		for f in "$out"/*.png; do cp "$f" "$here/golden/$(basename "$f")"; done
	else
		for f in "${fixtures[@]}"; do
			[ -f "$out/$f.png" ] || { echo "no picture of $f in $out: not updated" >&2; exit 1; }
			cp "$out/$f.png" "$here/golden/$f.png"
		done
	fi
	echo "goldens updated from $out: ${fixtures[*]:-all}"
	exit 0
fi
loose=""
[ "$method" = gl_compatibility ] && loose="--compat"
python3 "$here/check.py" --results "$out" $loose ${fixtures[@]+"${fixtures[@]}"}
