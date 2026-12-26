#!/usr/bin/env bash
# Camera exposure in the Compatibility renderer looks as in Forward+: emission, sky reflections and sky ambient
# follow CameraAttributes, with and without physical light units (task 873).
# Usage: webgpu_tests/gl_exposure/run.sh [editor binary]
# It draws the variants with Forward+ (native Vulkan) and with the Compatibility renderer, which is judged against
# them. OUT=<dir> keeps the pictures; MOBILE=1 also draws them with Forward Mobile, for a look.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
bin="${1:-$here/../../bin/godot.linuxbsd.editor.x86_64}"
bin="$(realpath "$bin")"
status=0
tmp="$(mktemp -d)"
trap 'rm -r "$tmp"' EXIT
out="$(realpath -m "${OUT:-$tmp/shots}")"
cp -r "$here/project" "$tmp/project"
run=()
if [ -z "${GL_EXPOSURE_NO_XVFB:-}" ]; then
	run=(xvfb-run -a -s "-screen 0 1920x1080x24")
fi
export XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" XDG_CACHE_HOME="$tmp/cache"
draw() { # <method> <driver> <args...>
	local method="$1" driver="$2"
	shift 2
	"${run[@]}" "$bin" --path "$tmp/project" --rendering-method "$method" --rendering-driver "$driver" --audio-driver Dummy -- "$@"
}
for units in plain physical; do
	if [ "$units" = physical ]; then
		printf '[rendering]\n\nlights_and_shadows/use_physical_light_units=true\n' >"$tmp/project/override.cfg"
	fi
	mkdir -p "$out/$units/forward_plus" "$out/$units/gl_compatibility"
	draw forward_plus vulkan "$out/$units/forward_plus"
	if [ -n "${MOBILE:-}" ]; then
		mkdir -p "$out/$units/mobile"
		draw mobile vulkan "$out/$units/mobile"
	fi
	# The real card under Xvfb, where there is an NVIDIA one; llvmpipe otherwise.
	(
		if command -v nvidia-smi >/dev/null; then
			export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
		fi
		draw gl_compatibility opengl3 "$out/$units/gl_compatibility" "$out/$units/forward_plus"
	) || status=1
done
exit $status
