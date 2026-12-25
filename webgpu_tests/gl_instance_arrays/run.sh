#!/usr/bin/env bash
# MultiMesh and particle draws on the Compatibility renderer (task 848): exports ./project from a WebGL 2 template and, in
# real-GPU Chrome on a hidden display, counts the GL calls a frame with 1, 50 and 500 of each, still and changing, and
# checks that a scene reached by freeing and reallocating instance buffers and meshes draws like a freshly built one, on the
# web (where it must also leave no more vertex arrays alive) and natively (where GL reuses the freed names). ~2 min.
# Arguments after the editor go to run.mjs.
#   webgpu_tests/gl_instance_arrays/run.sh <webgl template zip> <work dir> [editor binary] [--counts-only|--shots <dir>|--compare <dir>]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
status=0
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site" "$@" || status=1
[[ " $* " == *" --counts-only "* ]] && exit "$status"
rm -rf "$W/native" && mkdir -p "$W/native/data" "$W/native/config" "$W/native/cache"
cp -r "$HERE/project" "$W/native/project"
for name in colors plain custom flat mesh runs particles lifetime reverse depth; do
	for churn in 0 1; do
		XDG_DATA_HOME="$W/native/data" XDG_CONFIG_HOME="$W/native/config" XDG_CACHE_HOME="$W/native/cache" \
			Q="mode=shot&case=$name&churn=$churn" SHOT="$W/native/${name}_$churn.png" \
			xvfb-run -a -s "-screen 0 1280x720x24" "$EDITOR" --path "$W/native/project" --rendering-method gl_compatibility \
			--rendering-driver opengl3 --audio-driver Dummy --resolution 640x360 >"$W/native/${name}_$churn.log" 2>&1 || status=1
		if grep -qE 'SHADER ERROR|^ERROR' "$W/native/${name}_$churn.log"; then
			grep -E -m3 'SHADER ERROR|^ERROR' "$W/native/${name}_$churn.log"
			status=1
		fi
	done
done
node "$HERE/native.mjs" "$W/native" || status=1
exit "$status"
