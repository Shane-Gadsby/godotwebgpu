#!/usr/bin/env bash
# Which reflection probes light an object, how they blend and how they are captured in the Compatibility renderer
# (task 892). Usage: webgpu_tests/gl_reflection_probes/run.sh [editor binary]
# It draws the variants with Forward+ (native Vulkan) first, then with the Compatibility renderer, which is judged against them.
# OUT=<dir> keeps the pictures; MOBILE=1 also draws them with Forward Mobile, for a look.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
bin="${1:-$here/../../bin/godot.linuxbsd.editor.x86_64}"
bin="$(realpath "$bin")"
tmp="$(mktemp -d)"
trap 'rm -r "$tmp"' EXIT
out="$(realpath -m "${OUT:-$tmp/shots}")"
mkdir -p "$out/forward_plus" "$out/gl_compatibility"
cp -r "$here/project" "$tmp/project"
run=()
if [ -z "${GL_REFLECTION_PROBES_NO_XVFB:-}" ]; then
	run=(xvfb-run -a -s "-screen 0 1920x1080x24")
fi
export XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" XDG_CACHE_HOME="$tmp/cache"
draw() { # <method> <driver> <args...>
	local method="$1" driver="$2"
	shift 2
	"${run[@]}" "$bin" --path "$tmp/project" --rendering-method "$method" --rendering-driver "$driver" --audio-driver Dummy -- "$@"
}
draw forward_plus vulkan "$out/forward_plus"
if [ -n "${MOBILE:-}" ]; then
	mkdir -p "$out/mobile"
	draw mobile vulkan "$out/mobile"
fi
# The real card under Xvfb, where there is an NVIDIA one; llvmpipe otherwise.
if command -v nvidia-smi >/dev/null; then
	export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
fi
draw gl_compatibility opengl3 "$out/gl_compatibility" "$out/forward_plus"
# Again with more than two probes per object: the probes are then octahedral maps in one array, and the many_ pictures
# are judged. MAX_PER_OBJECT=2 shows the many_ ones failing.
printf '[rendering]\n\ngl_compatibility/reflection_probes/max_per_object=%s\n' "${MAX_PER_OBJECT:-8}" >"$tmp/project/override.cfg"
mkdir -p "$out/probe_array"
draw gl_compatibility opengl3 "$out/probe_array" "$out/forward_plus" "$out/gl_compatibility"
