#!/usr/bin/env bash
# Records the native clips (occlusion_clips.mjs makes the web ones from the traces this writes):
#   ./make_native.sh <editor binary> <output dir>
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../lib/silent.sh"
editor="$1"
out="$(readlink -f "$2")"
here="$(dirname "$(readlink -f "$0")")"
mkdir -p "$out"
for mode in off on; do
	"$editor" --headless --audio-driver Dummy --path "$here" -- --mode=$mode --out="$out/native_wall_$mode.wav" --trace="$out/native_wall_$mode.json"
done
