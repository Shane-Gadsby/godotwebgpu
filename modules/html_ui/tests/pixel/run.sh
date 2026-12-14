#!/usr/bin/env bash
# Pixel run: Chrome shots, Godot shots (a real window on Xvfb, Vulkan Forward+, the card), comparison.
#
#   run.sh [--binary <godot>] [--no-chrome] [--no-godot] [--keep-display] [fixture ...]
#
# --binary     the Godot editor binary; default bin/godot.linuxbsd.editor.x86_64 of the worktree this script lives in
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
fixtures=()
while [ $# -gt 0 ]; do
	case "$1" in
	--binary) shift; binary="$1" ;;
	--no-chrome) chrome=0 ;;
	--no-godot) godot=0 ;;
	--*) echo "unknown option $1" >&2; exit 64 ;;
	*) fixtures+=("${1%.html}") ;;
	esac
	shift
done
if [ "$chrome" = 1 ]; then
	node "$here/chrome_shot.mjs" "${fixtures[@]}"
fi
if [ "$godot" = 1 ]; then
	[ -x "$binary" ] || { echo "Godot binary not found or not executable: $binary" >&2; exit 66; }
	for f in "${fixtures[@]:-}"; do [ -n "$f" ] && rm -f "$here/results/godot/$f.png"; done
	[ ${#fixtures[@]} -eq 0 ] && rm -f "$here"/results/godot/*.png
	# A hidden display, silent audio, the Vulkan driver on the card. The window is the size of the shots.
	silent=/mnt/109313D2109313D2/applications/silent-audio/silent-audio.sh
	[ -x "$silent" ] || silent=""
	$silent xvfb-run -a -s "-screen 0 800x600x24" timeout 300 "$binary" --path "$here" --rendering-driver vulkan --rendering-method forward_plus \
		--resolution 400x300 -s res://shot.gd -- "${fixtures[@]}" 2>&1 | grep -E "^  |^shot:|SHADER ERROR|Vulkan|GPU|ERROR: " | grep -v "leaked" || true
fi
python3 "$here/compare.py" "${fixtures[@]}"
