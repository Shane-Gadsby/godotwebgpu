#!/usr/bin/env bash
# Specular light in the Compatibility renderer looks as in Forward+: reflections stay without ambient light (task 965),
# and rough metals keep the energy of multiple scattering (task 962).
# Usage: webgpu_tests/gl_specular/run.sh [editor binary]
# It draws rows of spheres with Forward+ (native Vulkan) and with the Compatibility renderer, which is judged against
# them. OUT=<dir> keeps the pictures.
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
if [ -z "${GL_SPECULAR_NO_XVFB:-}" ]; then
	run=(xvfb-run -a -s "-screen 0 1920x1080x24")
fi
export XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" XDG_CACHE_HOME="$tmp/cache"
draw() { # <method> <driver> <args...>
	local method="$1" driver="$2"
	shift 2
	"${run[@]}" "$bin" --path "$tmp/project" --rendering-method "$method" --rendering-driver "$driver" --audio-driver Dummy -- "$@"
}
draw forward_plus vulkan "$out/forward_plus"
# The real card under Xvfb, where there is an NVIDIA one; llvmpipe otherwise.
if command -v nvidia-smi >/dev/null; then
	export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
fi
draw gl_compatibility opengl3 "$out/gl_compatibility" "$out/forward_plus"
