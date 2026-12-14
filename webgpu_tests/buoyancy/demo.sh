#!/usr/bin/env bash
# Renders the demo shots of demo.gd to videos (or stills) on a hidden Xvfb display, with Godot's own movie writer, so no
# screen is grabbed and nothing touches the real desktop. Needs the editor on native Vulkan and ffmpeg.
# Usage: demo.sh <out dir> [shots...]        (default shots: boat turn debris under)
#   FRAMES=<n>   stops each shot after n frames, writes PNG stills of them instead of a video (to look at a shot fast)
#   GODOT=<binary>   (default bin/godot.linuxbsd.editor.dev.x86_64)
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${GODOT:-$ROOT/bin/godot.linuxbsd.editor.dev.x86_64}"
OUT="$(realpath -m "${1:?usage: demo.sh <out dir> [shots...]}")"
shift || true
SHOTS=("$@")
[[ ${#SHOTS[@]} -gt 0 ]] || SHOTS=(boat turn debris under)
mkdir -p "$OUT"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp "$HERE"/*.gd "$WORK/"
printf 'config_version=5\n[application]\nconfig/name="buoyancy_demo"\n[physics]\n3d/physics_ticks_per_second=60\n[rendering]\nanti_aliasing/quality/msaa_3d=1\nwater/quality=2\n' > "$WORK/project.godot"

run_shot() {
	local shot="$1"
	local args=(--rendering-driver vulkan --resolution 1280x720 --fixed-fps 30 --path "$WORK" -s demo.gd)
	if [[ -n "${FRAMES:-}" ]]; then
		SHOT="$shot" "$GODOT" "${args[@]}" --write-movie "$OUT/$shot.png" --quit-after "$FRAMES" > "$OUT/$shot.log" 2>&1 || true
	else
		SHOT="$shot" "$GODOT" "${args[@]}" --write-movie "$WORK/$shot.avi" > "$OUT/$shot.log" 2>&1 || true
		ffmpeg -y -loglevel error -i "$WORK/$shot.avi" -c:v libx264 -pix_fmt yuv420p -crf 20 "$OUT/$shot.mp4"
	fi
}
export -f run_shot 2>/dev/null || true
for s in "${SHOTS[@]}"; do
	run_shot "$s"
done
echo "done: $OUT"
