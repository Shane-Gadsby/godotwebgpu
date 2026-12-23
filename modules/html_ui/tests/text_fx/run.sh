#!/usr/bin/env bash
# Text effects pixel run (task 292): renders the fixtures in a real window (Vulkan Forward+ on the card, under Xvfb) at fixed times, then
# checks them (check.py): against the stored frames in golden/, and for what must hold of any correct picture (the typewriter draws
# a subset of the final picture and moves nothing, effects move glyphs a control line does not, reduced motion holds still).
#
#   run.sh [--binary <godot>] [--update] [--selftest] [fixture ...]
#
# --update   store what was rendered as the new golden frames (look at them first: there is no Chrome to say what is right)
# --selftest also proves the checks can fail, on pictures made wrong on purpose
# Run `pb proc godot-native-window` and `pb proc gpu-preflight` first; a black shot is the card's frames not reaching Xvfb.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../../../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
update=0
selftest=0
fixtures=()
while [ $# -gt 0 ]; do
	case "$1" in
	--binary) shift; binary="$1" ;;
	--update) update=1 ;;
	--selftest) selftest=1 ;;
	--*) echo "unknown option $1" >&2; exit 64 ;;
	*) fixtures+=("${1%.html}") ;;
	esac
	shift
done
[ -x "$binary" ] || { echo "Godot binary not found or not executable: $binary" >&2; exit 66; }
out="$here/results"
rm -rf "$out"
mkdir -p "$out"
silent=/mnt/109313D2109313D2/applications/silent-audio/silent-audio.sh
# The wrapper needs a PulseAudio server; a build-queue job has none (PULSE_SERVER=unix:/nonexistent), so run without it there (task 768).
{ [ -x "$silent" ] && pactl info >/dev/null 2>&1; } || silent=""
PULSE_SINK="${PULSE_SINK:-claude_silent}" $silent xvfb-run -a -s "-screen 0 800x600x24" timeout 300 "$binary" --path "$here" --rendering-driver vulkan \
	--rendering-method forward_plus --resolution 400x240 -s res://capture.gd -- "${fixtures[@]}" --out "$out" 2>&1 \
	| grep -E "^  |SHADER ERROR|Vulkan|ERROR: |SCRIPT" | grep -v leaked || true
args=()
[ "$update" = 1 ] && args+=(--update)
[ "$selftest" = 1 ] && args+=(--selftest)
python3 -I "$here/check.py" "${args[@]}" "${fixtures[@]}"
