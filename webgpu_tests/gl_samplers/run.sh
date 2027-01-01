#!/usr/bin/env bash
# One texture sampled two ways (task 859): two sampler uniforms with different filter, repeat or mipmap hints, a canvas
# batch's own texture read through a uniform, and materials that disagree drawn in turn, in 2D and 3D. Forward+ and Mobile
# keep that state in samplers; OpenGL needs sampler objects for it (drivers/gles3/gl_samplers.h).
#   webgpu_tests/gl_samplers/run.sh [editor binary]   # RENDERERS="forward_plus mobile gl_compatibility"
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
BIN="$(realpath "${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}")"
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
cp -r "$HERE/project" "$W/project"
status=0
for r in ${RENDERERS:-gl_compatibility forward_plus mobile}; do
	echo "== $r"
	XDG_CONFIG_HOME="$W/config" XDG_DATA_HOME="$W/data" XDG_CACHE_HOME="$W/cache" __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1 \
		timeout 120 xvfb-run -a -s "-screen 0 1280x720x24" "$BIN" --path "$W/project" --rendering-method "$r" --audio-driver Dummy 2>&1 |
		grep -E "GL_SAMPLERS|FAIL|ERROR|^(OpenGL|Vulkan) " | tee "$W/out"
	grep -q "GL_SAMPLERS PASS" "$W/out" || status=1
done
exit $status
