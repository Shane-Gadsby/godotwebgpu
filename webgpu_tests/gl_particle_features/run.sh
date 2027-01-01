#!/usr/bin/env bash
# Particle features of the Compatibility renderer (tasks 878 and 967): vector field attractors, SDF colliders,
# emit_particle(), emission interpolation and sub-emitters. Draws the reference pictures with native Forward+ and Compatibility, exports ./project from a
# WebGL 2 template and, in real-GPU Chrome on a hidden display, counts the WebGL calls a frame and compares the pictures, with
# Chrome's ANGLE on Vulkan and then on OpenGL (pictures only). ~3 min. Arguments after the editor go to run.mjs.
#   webgpu_tests/gl_particle_features/run.sh <webgl template zip> <work dir> [editor binary] [--counts-only|--shots <dir>]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
# The real GPU where there is an NVIDIA one: its compiler miscompiled the particle shader where llvmpipe and ANGLE did not
# (task 1000). GL_PARTICLE_FEATURES_SOFTWARE=1 keeps the default GL (llvmpipe under xvfb).
if [[ -z "${GL_PARTICLE_FEATURES_SOFTWARE:-}" ]] && command -v nvidia-smi >/dev/null; then
	export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
fi
rm -rf "$W/native_gl" "$W/reference"
mkdir -p "$W/reference" "$W/native_gl" "$W/xdg"
W="$(cd "$W" && pwd)"
rm -rf "$W/native" && cp -r "$HERE/project" "$W/native"
XDG_DATA_HOME="$W/xdg/data" XDG_CONFIG_HOME="$W/xdg/config" XDG_CACHE_HOME="$W/xdg/cache" \
	timeout 200 "$EDITOR" --headless --path "$W/native" --import >"$W/import.log" 2>&1
for c in field sdf emit emit2d interp sub_constant sub_end sub_collision sub2d sub2d_start sub2d_twice; do
	XDG_DATA_HOME="$W/xdg/data" XDG_CONFIG_HOME="$W/xdg/config" XDG_CACHE_HOME="$W/xdg/cache" \
		Q="mode=shot&case=$c" SHOTDIR="$W/reference" timeout 120 xvfb-run -a -s "-screen 0 1280x720x24" \
		"$EDITOR" --path "$W/native" --audio-driver Dummy --rendering-method forward_plus --rendering-driver vulkan >"$W/reference/$c.log" 2>&1
	grep -q "Forward+" "$W/reference/$c.log" || { echo "reference $c did not run on Forward+, see $W/reference/$c.log"; exit 1; }
	XDG_DATA_HOME="$W/xdg/data" XDG_CONFIG_HOME="$W/xdg/config" XDG_CACHE_HOME="$W/xdg/cache" \
		Q="mode=shot&case=$c" SHOTDIR="$W/native_gl" timeout 200 xvfb-run -a -s "-screen 0 1280x720x24" \
		"$EDITOR" --path "$W/native" --audio-driver Dummy --rendering-method gl_compatibility --rendering-driver opengl3 >"$W/native_gl/$c.log" 2>&1 ||
		echo "native Compatibility $c failed, see $W/native_gl/$c.log"
done
echo "native Compatibility ran on: $(grep -h -o 'Using Device: .*' "$W"/native_gl/*.log | sort -u | paste -sd ';')"
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
# Chrome's ANGLE on Vulkan, then on OpenGL, whose GLSL compiler is the card's own.
status=0
for angle in vulkan gl; do
	xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site" --reference "$W/reference" --native-gl "$W/native_gl" --angle "$angle" "$@" || status=1
done
exit $status
