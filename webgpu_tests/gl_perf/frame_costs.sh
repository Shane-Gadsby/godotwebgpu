#!/usr/bin/env bash
# The fixed GL calls of a WebGL 2 frame (task 841): exports the frame_costs fixture from a WebGL 2 template, loads it in
# real-GPU Chrome on a hidden display, counts the calls of a settled frame and checks them against the limits (~1 min).
#   webgpu_tests/gl_perf/frame_costs.sh <webgl template zip> <work dir> [editor binary]
# Run it under the gpu lock. It fails on a template from before task 841.
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"
EDITOR="${3:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
PROJECT_DIR="$HERE/frame_costs" "$HERE/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
rc=0
for scene in "" "area=1"; do
	out="$W/frame_costs${scene:+_area}"
	xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/frame_costs/run.mjs" --dir "$W/export/site" --scene "$scene" --out "$out" >"$out.log" || exit 1
	echo "-- ${scene:-no area light}"
	python3 -I "$HERE/frame_costs/check.py" "$out.json" || rc=1
done
exit $rc
