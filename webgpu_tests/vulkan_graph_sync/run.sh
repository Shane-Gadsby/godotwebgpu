#!/bin/bash
# The frame graph's barriers, checked by Vulkan synchronisation validation on a small compute frame (main.gd).
# Usage: run.sh [editor binary]. Needs lavapipe (CPU Vulkan) or any Vulkan device, xvfb-run and the Khronos validation
# layer (set VK_LAYER_PATH when it is not installed system wide). Exits 0 (pass), 1 (hazard) or 77 (cannot be checked).
here=$(cd "$(dirname "$0")" && pwd)
bin=${1:-$here/../../bin/godot.linuxbsd.editor.x86_64}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp "$here"/project.godot "$here"/main.tscn "$here"/main.gd "$tmp"/
export XDG_CONFIG_HOME="$tmp/x" XDG_DATA_HOME="$tmp/x" XDG_CACHE_HOME="$tmp/x"
lvp=/usr/share/vulkan/icd.d/lvp_icd.json
[ -f $lvp ] && export VK_DRIVER_FILES=$lvp VK_ICD_FILENAMES=$lvp
export VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation VK_LOADER_DEBUG=layer VK_LAYER_VALIDATE_SYNC=1
# Without this the layer does not follow what shaders read and write through descriptors, and finds nothing.
export VK_LAYER_SYNCVAL_SHADER_ACCESSES_HEURISTIC=1
xvfb-run -a -s "-screen 0 320x240x24" timeout 600 "$bin" --path "$tmp" --rendering-driver vulkan --audio-driver Dummy > "$tmp/log" 2>&1
if ! grep -q 'Insert instance layer "VK_LAYER_KHRONOS_validation"' "$tmp/log"; then
	echo "SKIP: the validation layer did not load"
	exit 77
fi
if ! grep -q "SYNC done 7" "$tmp/log"; then
	echo "FAIL: the frame did not run"
	tail -20 "$tmp/log"
	exit 1
fi
if grep -q "SYNC-HAZARD" "$tmp/log"; then
	echo "FAIL: $(grep -c SYNC-HAZARD "$tmp/log") synchronisation hazards"
	grep -A3 -m1 "SYNC-HAZARD" "$tmp/log"
	exit 1
fi
echo "PASS"
