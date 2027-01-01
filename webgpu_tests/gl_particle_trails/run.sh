#!/usr/bin/env bash
# GPUParticles trails in the Compatibility renderer (task 909): ribbon and tube trail meshes, camera-aligned trails, local
# coordinates, the draw orders, a custom trail shader, emit_particle() and 2D trails draw as native Forward+ does, natively
# and in real-GPU Chrome (ANGLE on Vulkan, then on OpenGL), with the GL calls a frame printed; hidden display (~3 min).
#   webgpu_tests/gl_particle_trails/run.sh <webgl template zip> <work dir> [editor binary] [--counts-only|--shots <dir>]
# NATIVE_ONLY=1 skips the export and the browser (the template is then not used).
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
# As gl_particle_features: the card's own GL compiler where there is an NVIDIA one.
if [[ -z "${GL_PARTICLE_TRAILS_SOFTWARE:-}" ]] && command -v nvidia-smi >/dev/null; then
	export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
fi
rm -rf "$W/native_gl" "$W/reference"
mkdir -p "$W/reference" "$W/native_gl" "$W/xdg"
W="$(cd "$W" && pwd)"
rm -rf "$W/native" && cp -r "$HERE/project" "$W/native"
XDG_DATA_HOME="$W/xdg/data" XDG_CONFIG_HOME="$W/xdg/config" XDG_CACHE_HOME="$W/xdg/cache" \
	timeout 200 "$EDITOR" --headless --path "$W/native" --import >"$W/import.log" 2>&1
CASES="ribbon tube billboard local reverse lifetime depth custom emit trails2d"
for c in $CASES; do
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
if [[ -n "${NATIVE_ONLY:-}" ]]; then
	node "$HERE/run.mjs" --reference "$W/reference" --native-gl "$W/native_gl" --native-only "$@"
	exit
fi
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
status=0
for angle in vulkan gl; do
	xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site" --reference "$W/reference" --native-gl "$W/native_gl" --angle "$angle" "$@" || status=1
done
exit $status
