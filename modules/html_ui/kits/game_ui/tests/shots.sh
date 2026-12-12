#!/usr/bin/env bash
# Stills of every kit screen: shots.sh <out dir> [shots.gd arguments...]. Runs on a hidden display with sound to the silent sink.
# SIZE=1280x720 (the window), the stretch settings of the project make the layout the same size at 4K and a taller one in portrait.
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../../.." && pwd)"
G="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
OUT="$1"; shift
SIZE="${SIZE:-1280x720}"
SILENT=/mnt/109313D2109313D2/applications/silent-audio/silent-audio.sh
mkdir -p "$OUT"
cd "$HERE/.."
timeout 900 "$SILENT" xvfb-run -a -s "-screen 0 3840x2160x24" "$G" --path . --resolution "$SIZE" --rendering-driver vulkan -s res://tests/shots.gd -- --out="$OUT" --size="$SIZE" "$@" 2>&1 | grep -E "SHOT|ERROR|WARNING|SCRIPT|Vulkan [0-9]" | grep -v "leaked"
