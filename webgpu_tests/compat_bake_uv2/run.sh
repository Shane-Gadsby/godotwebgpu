#!/usr/bin/env bash
# RenderingServer.bake_render_uv2() in the Compatibility renderer against Forward+: albedo, normal, ORM and emission
# of materials baked to UV2 (board task 966). Opens windows on a hidden display; needs a real Vulkan and OpenGL
# device. Under a minute.
#
#   run.sh [path to the editor binary]     default: the editor binary in bin/ of this tree
#   KEEP=<dir> run.sh                      keep the images there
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

for method in forward_plus gl_compatibility; do
	driver=vulkan
	[ "$method" = gl_compatibility ] && driver=opengl3
	mkdir -p "$out/$method"
	timeout 180 xvfb-run -a -s "-screen 0 640x480x24" "$godot" --path "$work/project" --audio-driver Dummy \
		--rendering-method "$method" --rendering-driver "$driver" --script res://render.gd -- "$out/$method" > "$work/$method.log" 2>&1
	grep -q "^done $method$" "$work/$method.log" || { echo "FAIL: the '$method' run did not finish"; tail -20 "$work/$method.log"; exit 1; }
	grep -i "llvmpipe\|SHADER ERROR\|Shader compilation failed\|^ERROR" "$work/$method.log" && { echo "FAIL: '$method'"; exit 1; }
done
"$godot" --headless --path "$work/project" --script res://compare.gd -- "$out/gl_compatibility" "$out/forward_plus"
