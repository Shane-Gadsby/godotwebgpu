#!/usr/bin/env bash
# Records the native clips (reverb_clips.mjs makes the web ones from the impulse responses and the dry sound this writes):
#   ./make_native.sh <editor binary> <output dir>
# Each of a small room, a hall (at High quality, its reverb is 3 s) and open ground, with the reverb off and on, each
# about 12 s long in real time. Everything it plays goes to the Dummy driver: nothing is audible.
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../lib/silent.sh"
editor="$1"
out="$(readlink -f "$2")"
here="$(dirname "$(readlink -f "$0")")"
mkdir -p "$out"
for room in small hall outdoor; do
	quality=1
	if [ "$room" = "hall" ]; then
		quality=2
	fi
	for mode in off on; do
		"$editor" --headless --audio-driver Dummy --path "$here" -- --room=$room --mode=$mode --quality=$quality \
			--out="$out/native_${room}_$mode.wav" --ir="$out/native_${room}.ir.f32" --source="$out/source.f32" \
			--stats="$out/native_${room}_$mode.json"
	done
done
