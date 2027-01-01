#!/usr/bin/env bash
# A program with area light code that stands in for one without draws in the Compatibility renderer (task 982): no
# shadow cube map takes its tables' texture units. Exports ./project from a WebGL 2 template and runs it in real-GPU Chrome on a
# hidden display (~30 s).
#   webgpu_tests/gl_area_standin/run.sh <webgl template zip> <work dir> [editor binary]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR="${1:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
# The real card under Xvfb, where there is an NVIDIA one; the stand-ins need Chrome's GL backend (parallel compile).
if command -v nvidia-smi >/dev/null; then
	export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
fi
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site"
