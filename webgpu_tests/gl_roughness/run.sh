#!/usr/bin/env bash
# Rough reflections are blurred alike in the Compatibility renderer and in Forward+, at each radiance size (task 889).
# It draws the variants with Forward+ (native Vulkan) first, then with the Compatibility renderer, which is judged against them.
# OUT=<dir> keeps the pictures; MOBILE=1 also draws them with Forward Mobile, for a look.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
bin="${1:-$here/../../bin/godot.linuxbsd.editor.x86_64}"
bin="$(realpath "$bin")"
tmp="$(mktemp -d)"
trap 'rm -r "$tmp"' EXIT
out="$(realpath -m "${OUT:-$tmp/shots}")"
mkdir -p "$out"
cp -r "$here/project" "$tmp/project"
run=()
if [ -z "${GL_ROUGHNESS_NO_XVFB:-}" ]; then
	run=(xvfb-run -a -s "-screen 0 1920x1080x24")
fi
export XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" XDG_CACHE_HOME="$tmp/cache"
draw() { # <method> <driver> <args...>
	local method="$1" driver="$2"
	shift 2
	"${run[@]}" "$bin" --path "$tmp/project" --rendering-method "$method" --rendering-driver "$driver" --audio-driver Dummy -- "$@"
}
# Twice: with the default 8 roughness levels, and with 2 (rendering/reflections/sky_reflections/roughness_layers).
status=0
for layers in 8 2; do
	printf '[rendering]\nreflections/sky_reflections/roughness_layers=%s\n' "$layers" >"$tmp/project/override.cfg"
	o="$out/layers$layers"
	mkdir -p "$o/forward_plus" "$o/gl_compatibility"
	draw forward_plus vulkan "$o/forward_plus"
	if [ -n "${MOBILE:-}" ]; then
		mkdir -p "$o/mobile"
		draw mobile vulkan "$o/mobile"
	fi
	# The real card under Xvfb, where there is an NVIDIA one; llvmpipe otherwise.
	(
		if command -v nvidia-smi >/dev/null; then
			export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
		fi
		draw gl_compatibility opengl3 "$o/gl_compatibility" "$o/forward_plus"
	) || status=1
done
exit $status
