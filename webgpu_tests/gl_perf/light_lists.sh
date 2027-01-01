#!/usr/bin/env bash
# The light and probe lists kept between frames (task 849): exports the light_lists fixture from a WebGL 2 template and runs
# it in real-GPU Chrome on a hidden display. First its pixel check (lights and a probe moving, appearing and disappearing,
# with one view and with two), then the uniform uploads of a settled frame, which must send no light or shadow block
# (~2 min).
#   webgpu_tests/gl_perf/light_lists.sh <webgl template zip> <work dir> [editor binary]
# Run it under the gpu lock. The upload limit fails on a template from before task 849.
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"
EDITOR="${3:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
PROJECT_DIR="$HERE/light_lists" "$HERE/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
run() { xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/light_lists/run.mjs" --dir "$W/export/site" "$@"; }
rc=0
run --scene check=1 || rc=1
run --out "$W/still" || rc=1
run --scene move=1 --out "$W/move" || rc=1
python3 -I - "$W/still.json" <<'PY' || rc=1
import json, sys
n = json.load(open(sys.argv[1]))["perFrame"]
# A still frame writes no part of any light or shadow block (all sent with bufferSubData, but the directional ones).
ok = n["subData"] == 0 and n["data"] > 0
print(f"{'ok  ' if ok else 'FAIL'} uniform bufferSubData in a still frame: {n['subData']} (0), bufferData {n['data']} (some: the frame was drawn)")
sys.exit(0 if ok else 1)
PY
exit $rc
