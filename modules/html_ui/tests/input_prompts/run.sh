#!/usr/bin/env bash
# Input prompt pictures: renders the fixtures in a real window (Vulkan, Forward+, under Xvfb, on the card) and compares them with golden/.
#
#   run.sh [--binary <godot>] [--update] [--mutate] [fixture ...]
#
# --update  write the pictures into golden/ instead of comparing (look at them first)
# --mutate  the self test: bind `jump` on a pad to B instead of A; the rows that show it must fail, so a golden that cannot fail is caught
# Run `pb proc godot-native-window` and `pb proc gpu-preflight` first; a black picture is the card's frames not reaching Xvfb
# (pb proc black-frame-check), not a failing fixture.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../../../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
update=0
fixtures=()
while [ $# -gt 0 ]; do
	case "$1" in
	--binary) shift; binary="$1" ;;
	--update) update=1 ;;
	--mutate) export INPUT_PROMPTS_MUTATE=1 ;;
	--*) echo "unknown option $1" >&2; exit 64 ;;
	*) fixtures+=("${1%.html}") ;;
	esac
	shift
done
[ -x "$binary" ] || { echo "Godot binary not found or not executable: $binary" >&2; exit 66; }
out="$here/results"
[ "$update" = 1 ] && out="$here/golden"
mkdir -p "$out"
silent=/mnt/109313D2109313D2/applications/silent-audio/silent-audio.sh
# The wrapper needs a PulseAudio server; a build-queue job has none (PULSE_SERVER=unix:/nonexistent), so run without it there (task 768).
{ [ -x "$silent" ] && pactl info >/dev/null 2>&1; } || silent=""
$silent xvfb-run -a -s "-screen 0 800x600x24" timeout 300 "$binary" --path "$here" --rendering-driver vulkan --rendering-method forward_plus \
	--resolution 720x560 -s res://shot.gd -- "${fixtures[@]}" --out "$out" 2>&1 | grep -E "^  |^shot:|SHADER ERROR|Vulkan|GPU|ERROR: " | grep -v "leaked" || true
[ "$update" = 1 ] && exit 0
python3 "$here/compare.py" "${fixtures[@]}"
