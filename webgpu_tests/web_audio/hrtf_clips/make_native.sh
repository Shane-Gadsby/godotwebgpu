#!/usr/bin/env bash
# Records the native clips (hrtf_clips.mjs makes the web ones): ./make_native.sh <editor binary> <output dir>
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../lib/silent.sh"
editor="$1"
out="$(readlink -f "$2")"
here="$(dirname "$(readlink -f "$0")")"
mkdir -p "$out"
for motion in circle elevation left_right; do
	for mode in off on; do
		"$editor" --headless --audio-driver Dummy --path "$here" -- --mode=$mode --motion=$motion --out="$out/native_${motion}_$mode.wav"
	done
done
