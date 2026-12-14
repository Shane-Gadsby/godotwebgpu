#!/usr/bin/env bash
# The prompts clip (see video.gd): renders it with the movie writer in a real window on Xvfb and encodes H.264.
#
#   video.sh [--binary <godot>] <out.mp4>
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../../../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
if [ "${1:-}" = "--binary" ]; then binary="$2"; shift 2; fi
out="${1:?usage: video.sh [--binary godot] out.mp4}"
tmp="$(mktemp -d)"
silent=/mnt/109313D2109313D2/applications/silent-audio/silent-audio.sh
[ -x "$silent" ] || silent=""
$silent xvfb-run -a -s "-screen 0 1280x720x24" timeout 300 "$binary" --path "$here" --rendering-driver vulkan --rendering-method forward_plus \
	--resolution 960x540 --fixed-fps 30 --write-movie "$tmp/clip.avi" -s res://video.gd 2>&1 | grep -E "SHADER ERROR|SCRIPT ERROR|Vulkan|ERROR: " | grep -v leaked || true
ffmpeg -y -loglevel error -i "$tmp/clip.avi" -an -c:v libx264 -pix_fmt yuv420p -crf 20 -preset medium -movflags +faststart "$out"
rm -rf "$tmp"
