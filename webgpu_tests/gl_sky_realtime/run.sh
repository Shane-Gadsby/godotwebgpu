#!/usr/bin/env bash
# An animated sky's radiance map in the Compatibility renderer (task 888): it follows the sky every frame, as in
# Forward+, with fewer samples in the real-time mode. Natively it compares the pictures with the fully sampled map and
# with Forward+ (native Vulkan); with a WebGL 2 template it counts the work a frame in real-GPU Chrome.
#   webgpu_tests/gl_sky_realtime/run.sh <work dir> [webgl template zip] [editor binary] [--counts-only|--shots <dir>]
# OUT=<dir> keeps the native pictures.
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
W="$(realpath -m "${1:?work dir}")"; shift
TEMPLATE=""
[[ $# -gt 0 && "$1" != --* ]] && { TEMPLATE="$1"; shift; }
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
EDITOR="$(realpath "${EDITOR:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}")"
status=0
out="$(realpath -m "${OUT:-$W/shots}")"
rm -rf "$W/native" && mkdir -p "$W/native" "$out/forward_plus" "$out/gl_compatibility"
cp -r "$HERE/project" "$W/native/project"
draw() { # <method> <driver> <args...>
	local method="$1" driver="$2"
	shift 2
	XDG_CONFIG_HOME="$W/native/config" XDG_DATA_HOME="$W/native/data" XDG_CACHE_HOME="$W/native/cache" \
		xvfb-run -a -s "-screen 0 1920x1080x24" "$EDITOR" --path "$W/native/project" --rendering-method "$method" \
		--rendering-driver "$driver" --audio-driver Dummy -- "$@"
}
draw forward_plus vulkan "$out/forward_plus" || status=1
# The real card under Xvfb, where there is an NVIDIA one; llvmpipe otherwise.
(
	if command -v nvidia-smi >/dev/null; then
		export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
	fi
	draw gl_compatibility opengl3 "$out/gl_compatibility" "$out/forward_plus"
) || status=1
if [[ -n "$TEMPLATE" ]]; then
	PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
	xvfb-run -a -s "-screen 0 1920x1080x24" node "$HERE/run.mjs" --dir "$W/export/site" "$@" || status=1
fi
exit $status
