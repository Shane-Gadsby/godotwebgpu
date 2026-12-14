#!/usr/bin/env bash
# A short H.264 video of the demo driven by keyboard, then gamepad, with a key remapped (godot-native-window procedure: Xvfb, the movie
# writer, sound to the silent sink). tests/video.sh <out.mp4> [clean|scifi|fantasy|neutral] [tests/video_transition.gd]
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../../.." && pwd)"
G="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
OUT="$1"; STYLE="${2:-}"; SCRIPT="${3:-tests/video.gd}"
SILENT=/mnt/109313D2109313D2/applications/silent-audio/silent-audio.sh
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
cd "$HERE/.."
timeout 600 "$SILENT" xvfb-run -a -s "-screen 0 1920x1080x24" "$G" --path . --resolution 1280x720 --rendering-driver vulkan --fixed-fps 30 --write-movie "$TMP/clip.avi" -s "res://$SCRIPT" -- $STYLE 2>&1 | grep -E "ERROR|SCRIPT|Vulkan [0-9]" | grep -v leaked
ffmpeg -y -loglevel error -i "$TMP/clip.avi" -c:v libx264 -pix_fmt yuv420p -crf 22 -preset medium -an "$OUT"
ls -la "$OUT"
