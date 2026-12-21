#!/usr/bin/env bash
# Cost of TileMapLayer.occlusion_merge (bench.gd): occluders, build time, edit time, CPU and GPU frame time, unmerged
# against merged. Quarter size window over a full size 2D viewport, so the GPU time is not skewed by Xvfb
# (pb proc gpu-under-xvfb). Hold the gpu lock (media-gpu on the media server) while it runs.
# Usage: bench.sh [godot binary] [map: cave|city] [rounds] [frames] [lights]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${1:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
MAP="${2:-cave}"; ROUNDS="${3:-3}"; FRAMES="${4:-240}"; LIGHTS="${5:-6}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/home"
cp "$HERE/bench.gd" "$WORK/"
printf 'config_version=5\n[application]\nconfig/name="lighting_2d_occluders_bench"\n[display]\nwindow/size/viewport_width=1920\nwindow/size/viewport_height=1080\nwindow/size/window_width_override=480\nwindow/size/window_height_override=270\nwindow/vsync/vsync_mode=0\nwindow/stretch/mode="viewport"\n[rendering]\nrenderer/rendering_method="forward_plus"\n' > "$WORK/project.godot"
XDG_CONFIG_HOME="$WORK/home/config" XDG_DATA_HOME="$WORK/home/data" XDG_CACHE_HOME="$WORK/home/cache" \
	timeout 900 xvfb-run -a -s "-screen 0 1280x720x24" "$GODOT" --path "$WORK" --rendering-driver vulkan --audio-driver Dummy \
	-s bench.gd -- "map=$MAP" "rounds=$ROUNDS" "frames=$FRAMES" "lights=$LIGHTS" 2>&1 | grep -E '^(INFO|ROW)|ERROR'
