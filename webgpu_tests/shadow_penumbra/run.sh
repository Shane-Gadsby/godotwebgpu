#!/usr/bin/env bash
# Soft sun shadows (PCSS) at a short shadow distance: penumbra widths and the MetaHuman hair shell (task 1129).
# Native Forward+ under Xvfb on the real GPU, a few seconds. Usage: webgpu_tests/shadow_penumbra/run.sh [editor binary] [metahuman_shaders.h]
set -eu
dir="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$dir/../.." && pwd)"
godot="${1:-$root/bin/godot.linuxbsd.editor.x86_64}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
cp -r "$dir/project" "$work/project"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
timeout 300 xvfb-run -a -s "-screen 0 1920x1080x24" "$godot" --path "$work/project" --rendering-driver vulkan \
	--audio-driver Dummy -- "${2:-$root/modules/metahuman/editor/metahuman_shaders.h}"
