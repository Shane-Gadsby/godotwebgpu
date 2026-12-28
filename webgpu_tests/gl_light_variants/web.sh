#!/usr/bin/env bash
# The Compatibility renderer's choice of lighting variants follows the browser (task 847). Where programs compile in the
# background (Chrome), a light first reaching objects builds their programs, as before. Where they cannot (Firefox; in
# Chrome, with wait_for_shaders) no program may be built then, or the frame stalls. Exports web_project/ twice from a
# WebGL 2 template and counts linkProgram calls on a hidden display, then exports project/ (which waits for shaders) and
# runs its checks in the page (~1 min).
#   webgpu_tests/gl_light_variants/web.sh <webgl template zip> <work dir> [editor binary]
# BROWSER=firefox runs it in Playwright's Firefox, which has no KHR_parallel_shader_compile, so neither export may build.
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR="${1:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
mkdir -p "$W/waiting_project"
cp -r "$HERE/web_project/." "$W/waiting_project/"
printf 'gl_compatibility/wait_for_shaders=true\n' >> "$W/waiting_project/project.godot"
PROJECT_DIR="$HERE/web_project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/parallel" "$EDITOR" | tail -1 || exit 1
PROJECT_DIR="$W/waiting_project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/waiting" "$EDITOR" | tail -1 || exit 1
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/scene" "$EDITOR" | tail -1 || exit 1
source "$HERE/../lib/silent.sh"
if command -v nvidia-smi >/dev/null; then
	export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
fi
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/web.mjs" --parallel "$W/parallel/site" --waiting "$W/waiting/site" \
	--scene "$W/scene/site" --browser "${BROWSER:-chrome}"
