#!/usr/bin/env bash
# Depth of field in the Compatibility renderer (board task 914) against Forward+ (Vulkan): each bokeh shape and quality,
# near and far, the physical camera. Opens a window on a hidden display; about a minute.
#
#   run.sh [editor binary] [directory for the pictures]
# An editor built before the change draws every blurred mode sharp, and fails.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
godot="${1:-$here/../../bin/godot.linuxbsd.editor.x86_64}"
[ -x "$godot" ] || { echo "no editor binary: build one or pass its path"; exit 2; }
godot="$(realpath "$godot")"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
pictures="${2:-$work/pictures}"
mkdir -p "$work/project" "$work/config" "$work/data" "$work/cache" "$pictures/forward_plus" "$pictures/gl_compatibility"
pictures="$(realpath "$pictures")"
# The GPU, not llvmpipe, where there is an NVIDIA one.
if command -v nvidia-smi > /dev/null; then
	export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
fi
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
touch "$work/project/project.godot"
cp "$here/dof.gd" "$work/project/"

run() {
	local method="$1" driver="$2"
	shift 2
	timeout 600 xvfb-run -a -s "-screen 0 1280x720x24" "$godot" --path "$work/project" --audio-driver Dummy \
		--rendering-method "$method" --rendering-driver "$driver" --script res://dof.gd -- "$pictures/$method" "$@"
}
run forward_plus vulkan > "$work/fp.log" 2>&1 || { cat "$work/fp.log"; exit 1; }
run gl_compatibility opengl3 "$pictures/forward_plus" 2>&1 | tee "$work/log" | grep -v '^$'
grep -q "^gl_dof: passed" "$work/log"
