#!/usr/bin/env bash
# Particle draw order and camera alignment in the Compatibility renderer (task 877). Draws the reference pictures with
# native Forward+, exports ./project from a WebGL 2 template and, in real-GPU Chrome on a hidden display, counts
# read-backs and console warnings and compares the pictures. ~2 min. Arguments after the editor go to run.mjs.
#   webgpu_tests/gl_particle_order/run.sh <webgl template zip> <work dir> [editor binary] [--counts-only|--shots <dir>]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
rm -rf "$W/native_gl"
mkdir -p "$W/reference" "$W/native_gl" "$W/xdg"
W="$(cd "$W" && pwd)"
rm -rf "$W/native" && cp -r "$HERE/project" "$W/native"
for c in depth reverse reverse2d align cams turning; do
	XDG_DATA_HOME="$W/xdg/data" XDG_CONFIG_HOME="$W/xdg/config" XDG_CACHE_HOME="$W/xdg/cache" \
		Q="mode=shot&case=$c" SHOTDIR="$W/reference" timeout 120 xvfb-run -a -s "-screen 0 1280x720x24" \
		"$EDITOR" --path "$W/native" --audio-driver Dummy --rendering-method forward_plus --rendering-driver vulkan >"$W/reference/$c.log" 2>&1
	grep -q "Forward+" "$W/reference/$c.log" || { echo "reference $c did not run on Forward+, see $W/reference/$c.log"; exit 1; }
	# The same natively on the Compatibility renderer (desktop OpenGL maps the read-back buffer instead).
	XDG_DATA_HOME="$W/xdg/data" XDG_CONFIG_HOME="$W/xdg/config" XDG_CACHE_HOME="$W/xdg/cache" \
		Q="mode=shot&case=$c" SHOTDIR="$W/native_gl" timeout 200 xvfb-run -a -s "-screen 0 1280x720x24" \
		"$EDITOR" --path "$W/native" --audio-driver Dummy --rendering-method gl_compatibility --rendering-driver opengl3 >"$W/native_gl/$c.log" 2>&1 ||
		echo "native Compatibility $c failed, see $W/native_gl/$c.log"
done
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site" --reference "$W/reference" --native-gl "$W/native_gl" "$@"
