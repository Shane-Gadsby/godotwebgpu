#!/usr/bin/env bash
# View transition frames: Chrome (vt_chrome.mjs) and Godot (vt_shot.gd, a real window on Xvfb, Vulkan Forward+) at the same times, then compared
# with compare.py (names <page>_t<ms>).
#
#   vt_run.sh [--binary <godot>] [--no-chrome] <page> ...
#
# Run `pb proc godot-native-window` and `pb proc gpu-preflight` first, as for run.sh.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../../../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
chrome=1
pages=()
while [ $# -gt 0 ]; do
	case "$1" in
	--binary) shift; binary="$1" ;;
	--no-chrome) chrome=0 ;;
	--*) echo "unknown option $1" >&2; exit 64 ;;
	*) pages+=("${1%.html}") ;;
	esac
	shift
done
[ ${#pages[@]} -gt 0 ] || { echo "usage: vt_run.sh <page> ..." >&2; exit 64; }
[ "$chrome" = 1 ] && node "$here/vt_chrome.mjs" "${pages[@]}"
for p in "${pages[@]}"; do rm -f "$here"/results/godot/"${p}"_t*.png; done
silent=/mnt/109313D2109313D2/applications/silent-audio/silent-audio.sh
[ -x "$silent" ] || silent=""
$silent xvfb-run -a -s "-screen 0 800x600x24" timeout 300 "$binary" --path "$here" --rendering-driver vulkan --rendering-method forward_plus \
	--resolution 400x300 -s res://vt_shot.gd -- "${pages[@]}" 2>&1 | grep -E "^  |^shot:|SHADER ERROR|ERROR: " | grep -v "leaked" || true
names=()
for p in "${pages[@]}"; do for f in "$here"/results/chrome/"${p}"_t*.png; do names+=("$(basename "$f" .png)"); done; done
python3 "$here/compare.py" "${names[@]}"
