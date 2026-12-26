#!/usr/bin/env bash
# The 3D screen texture's levels and filters in the Compatibility renderer, against Forward+ (board task 884). Opens
# windows on a hidden display; needs a real Vulkan and OpenGL device. About half a minute.
#
#   run.sh [path to the editor binary]     default: the editor binary in bin/ of this tree
#   KEEP=<dir> run.sh                      keep the pictures there
set -u
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
godot="${1:-$root/bin/godot.linuxbsd.editor.x86_64}"
[ -x "$godot" ] || { echo "no editor binary: build one or pass its path"; exit 2; }
godot="$(realpath "$godot")"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
out="${KEEP:-$work/out}"
mkdir -p "$work/project" "$work/config" "$work/data" "$work/cache" "$out"
out="$(realpath "$out")"
# Under Xvfb, OpenGL otherwise comes from Mesa (llvmpipe).
if command -v nvidia-smi > /dev/null; then
	export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
fi
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
printf '[rendering]\n' > "$work/project/project.godot"
cp "$here/render.gd" "$here/compare.gd" "$work/project/"

draw() { # <renderer> <driver>
	mkdir -p "$out/$1"
	timeout 180 xvfb-run -a -s "-screen 0 1280x720x24" "$godot" --path "$work/project" --audio-driver Dummy \
		--rendering-method "$1" --rendering-driver "$2" --script res://render.gd -- "$out/$1" > "$work/$1.log" 2>&1
	grep -q "^done $1$" "$work/$1.log" || { echo "FAIL: the '$1' run did not finish"; tail -20 "$work/$1.log"; exit 1; }
	grep -i "llvmpipe\|SHADER ERROR\|Shader compilation failed\|GL_INVALID\|feedback loop" "$work/$1.log" && { echo "FAIL: '$1'"; exit 1; }
}

draw forward_plus vulkan
draw gl_compatibility opengl3
"$godot" --headless --path "$work/project" --script res://compare.gd -- "$out/gl_compatibility" "$out/forward_plus"
