#!/usr/bin/env bash
# Alpha hash, alpha antialiasing and the screen-space roughness limiter in the Compatibility renderer, against Forward+
# (board task 874). Opens windows on a hidden display; needs a real Vulkan and OpenGL device. About a minute.
#
#   run.sh [path to the editor binary]     default: the editor binary in bin/ of this tree
#   KEEP=<dir> run.sh                      keep the pictures there
#   METHODS="forward_plus mobile gl_compatibility"   renderers to draw (the comparison is Compatibility against Forward+)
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

draw() { # <renderer> <folder>
	local driver=vulkan
	[ "$1" = gl_compatibility ] && driver=opengl3
	mkdir -p "$out/$2"
	timeout 180 xvfb-run -a -s "-screen 0 640x480x24" "$godot" --path "$work/project" --audio-driver Dummy \
		--rendering-method "$1" --rendering-driver "$driver" --script res://render.gd -- "$out/$2" > "$work/$2.log" 2>&1
	grep -q "^done $1$" "$work/$2.log" || { echo "FAIL: the '$2' run did not finish"; tail -20 "$work/$2.log"; exit 1; }
	grep -i "llvmpipe\|SHADER ERROR\|Shader compilation failed" "$work/$2.log" && { echo "FAIL: '$2'"; exit 1; }
}
compare() {
	"$godot" --headless --path "$work/project" --script res://compare.gd -- "$out/$1" "$out/forward_plus"
}

for method in ${METHODS:-forward_plus gl_compatibility}; do
	draw "$method" "$method"
done
status=0
compare gl_compatibility || status=1
# Again without the depth pre-pass, as on tile-based GPUs: the transparent pass must then write the depth itself.
printf 'driver/depth_prepass/enable=false\n' >> "$work/project/project.godot"
draw gl_compatibility no_prepass
echo "without the depth pre-pass:"
compare no_prepass || status=1
exit $status
