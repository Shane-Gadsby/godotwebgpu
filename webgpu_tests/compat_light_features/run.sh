#!/usr/bin/env bash
# Light projectors, per-light specular size and rolling shutter flicker in the Compatibility renderer, against Forward+
# (board task 868). Opens windows on a hidden display; needs a real Vulkan and OpenGL device. About a minute.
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

draw() { # <renderer>
	local driver=vulkan
	[ "$1" = gl_compatibility ] && driver=opengl3
	mkdir -p "$out/$1"
	timeout 180 xvfb-run -a -s "-screen 0 640x480x24" "$godot" --path "$work/project" --audio-driver Dummy --fixed-fps 60 \
		--rendering-method "$1" --rendering-driver "$driver" --script res://render.gd -- "$out/$1" > "$work/$1.log" 2>&1
	grep -q "^done $1$" "$work/$1.log" || { echo "FAIL: the '$1' run did not finish"; tail -20 "$work/$1.log"; exit 1; }
	grep -i "llvmpipe\|SHADER ERROR\|Shader compilation failed\|^ERROR" "$work/$1.log" && { echo "FAIL: '$1'"; exit 1; }
}

draw forward_plus
draw gl_compatibility
# Programs built so far after each case (surface, draw, specialization).
grep "^programs" "$work/gl_compatibility.log"
status=0
"$godot" --headless --path "$work/project" --script res://compare.gd -- "$out/gl_compatibility" "$out/forward_plus" || status=1

cp "$here/skip.gd" "$work/project/"
printf '[rendering]\ngl_compatibility/skip_unchanged_frames=true\n' > "$work/project/project.godot"
timeout 120 xvfb-run -a -s "-screen 0 640x480x24" "$godot" --path "$work/project" --audio-driver Dummy \
	--rendering-method gl_compatibility --rendering-driver opengl3 --script res://skip.gd > "$work/skip.log" 2>&1
grep "^flicker" "$work/skip.log"
if ! grep -q "^flicker false: 0 of 60" "$work/skip.log" || ! grep -q "^flicker true: 60 of 60" "$work/skip.log"; then
	echo "FAIL: with unchanged frames skipped, a steady light must draw none and a flickering one all"
	status=1
fi
exit $status
