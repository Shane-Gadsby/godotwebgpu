#!/usr/bin/env bash
# Emoji and symbol sheet against Chrome (task 244): Chrome's shot (headless, a raster of text: pb proc browser-headless), ours in a real
# window under Xvfb on Vulkan (pb proc godot-native-window), then emoji_compare.py. Needs the system's emoji and symbol fonts (Noto Color
# Emoji, Noto Sans Symbols 2) for both to draw them; exit status is the comparison's.
#
#   emoji_run.sh [--binary <godot>] [--no-chrome] [--no-system-fonts]
#
# --no-system-fonts turns the platform's fonts off in the Godot half: the comparison must then FAIL (what a web export without an
# emoji font draws), which is how the comparison itself is shown able to fail.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../../../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
chrome=1
extra=()
ours=emoji_sheet_ours.png
while [ $# -gt 0 ]; do
	case "$1" in
	--binary) shift; binary="$1" ;;
	--no-chrome) chrome=0 ;;
	--no-system-fonts) extra=(--no-system-fonts); ours=emoji_sheet_nosys_ours.png ;;
	*) echo "unknown option $1" >&2; exit 64 ;;
	esac
	shift
done
[ "$chrome" = 1 ] && node "$here/look_chrome.mjs" emoji_sheet
silent=/mnt/109313D2109313D2/applications/silent-audio/silent-audio.sh
[ -x "$silent" ] || silent=""
$silent xvfb-run -a -s "-screen 0 800x600x24" timeout 120 "$binary" --path "$here" --rendering-driver vulkan --resolution 800x600 \
	-s res://look_still.gd -- emoji_sheet "${extra[@]}" 2>&1 | grep -E "_ours:|SCRIPT ERROR|SHADER ERROR" || true
python3 "$here/emoji_compare.py" --ours "$here/results/look/$ours"
