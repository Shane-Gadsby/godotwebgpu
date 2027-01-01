#!/usr/bin/env bash
# Pixel run: Chrome shots, Godot shots (a real window on Xvfb, Vulkan Forward+, the card), comparison.
#
#   run.sh [--binary <godot>] [--renderer forward_plus|mobile|gl_compatibility] [--no-chrome] [--no-godot] [--keep-display] [fixture ...]
#
# --binary     the Godot editor binary; default bin/godot.linuxbsd.editor.x86_64 of the worktree this script lives in
# --renderer   the renderer the Godot half draws with (task 619): forward_plus (default, Vulkan), mobile (Vulkan, Forward Mobile) or
#              gl_compatibility (OpenGL 3, the renderer a WebGL 2 export runs). Pictures go to results/godot (forward_plus) or
#              results/godot-<renderer>, and compare.py judges them against the same Chrome shots with the numbers of tolerances.json
#              plus the overrides of tolerances_<renderer>.json (each one says why a renderer is allowed to differ).
# --no-chrome  reuse the Chrome shots already in results/chrome (they only change with a fixture or Chrome)
# --no-godot   skip the Godot shots and compare what is in results/godot
# Run `pb proc godot-native-window` and `pb proc gpu-preflight` first; the Godot half needs the real card, and a black shot is
# the card's frames not reaching Xvfb (pb proc black-frame-check), not a failing fixture. Exit status is compare.py's.
set -euo pipefail
# The date fields follow the operating system's locale (Chrome follows its own); the Chrome references are made with --lang=en-US.
export GODOT_HTML_UI_LOCALE=en_US
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../../../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
chrome=1
godot=1
renderer=forward_plus
fixtures=()
while [ $# -gt 0 ]; do
	case "$1" in
	--binary) shift; binary="$1" ;;
	--renderer) shift; renderer="$1" ;;
	--no-chrome) chrome=0 ;;
	--no-godot) godot=0 ;;
	--*) echo "unknown option $1" >&2; exit 64 ;;
	*) fixtures+=("${1%.html}") ;;
	esac
	shift
done
driver=vulkan
godot_out="$here/results/godot"
cmp_args=()
case "$renderer" in
forward_plus) ;;
mobile) godot_out="$here/results/godot-mobile" ;;
gl_compatibility) driver=opengl3; godot_out="$here/results/godot-gl_compatibility" ;;
*) echo "unknown renderer $renderer (forward_plus, mobile, gl_compatibility)" >&2; exit 64 ;;
esac
[ "$renderer" != forward_plus ] && cmp_args=(--godot "$godot_out" --diff "$godot_out-diff" --renderer "$renderer")
mkdir -p "$godot_out"
if [ "$chrome" = 1 ]; then
	# The fixtures of chrome_gpu.txt are shot by a headed Chrome on the card (task 801), which needs a display; the rest stay headless.
	# PIXEL_CHROME_GPU=0 shoots all of them headless, as before.
	xvfb-run -a -s "-screen 0 1920x1080x24" node "$here/chrome_shot.mjs" "${fixtures[@]}"
fi
if [ "$godot" = 1 ]; then
	[ -x "$binary" ] || { echo "Godot binary not found or not executable: $binary" >&2; exit 66; }
	for f in "${fixtures[@]:-}"; do [ -n "$f" ] && rm -f "$godot_out/$f.png"; done
	[ ${#fixtures[@]} -eq 0 ] && rm -f "$godot_out"/*.png
	# A hidden display, silent audio, the Vulkan driver on the card. The window is the size of the shots.
	# The silent-audio wrapper needs a PulseAudio server. A build-queue job has PULSE_SERVER=unix:/nonexistent, the wrapper (set -e)
	# then exits before it starts Godot, and the filter below hid that: every fixture came out "missing picture (godot)" (task 768).
	# With no server there is nothing to make silent, so run without it.
	silent=/mnt/109313D2109313D2/applications/silent-audio/silent-audio.sh
	{ [ -x "$silent" ] && pactl info >/dev/null 2>&1; } || silent=""
	godot_log="$godot_out/godot.log"
	set +e
	$silent xvfb-run -a -s "-screen 0 800x600x24" timeout 300 "$binary" --path "$here" --rendering-driver "$driver" --rendering-method "$renderer" \
		--resolution 400x300 -s res://shot.gd -- --out "$godot_out" "${fixtures[@]}" >"$godot_log" 2>&1
	godot_status=$?
	set -e
	grep -E "^  |^shot:|SHADER ERROR|Vulkan|OpenGL|GPU|ERROR: " "$godot_log" | grep -v "leaked" || true
	# Say why nothing was written, instead of leaving only "missing picture (godot)" per fixture.
	if ! grep -q "^shot:" "$godot_log"; then
		echo "Godot wrote no shots (exit status $godot_status, silent-audio wrapper: ${silent:-none}). Last lines of $godot_log:" >&2
		tail -n 15 "$godot_log" >&2 || true
	fi
fi
python3 "$here/compare.py" "${cmp_args[@]}" "${fixtures[@]}"
