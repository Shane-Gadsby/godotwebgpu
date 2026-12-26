#!/usr/bin/env bash
# The WebGL 2 fallback's start (board task 837): how many WebGL contexts it creates, how much script it downloads before the
# first frame, and that its glue has no WebGL 1 paths. Exports the web_renderer_modes fixture from this tree's editor and
# the two release templates (WEBGPU_TEMPLATE, WEBGL_TEMPLATE; default the nothreads dlink ones in bin/), then loads the
# exports in real-GPU Chrome on a hidden display (run.mjs). Run `pb proc browser-gpu` first.
# Usage: OUT=<scratch folder> run.sh [--skip-export] [--counts-only]
# --counts-only prints the counts and checks nothing (for a tree without the change).
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
source "$HERE/../lib/silent.sh"
: "${OUT:?set OUT to a scratch folder}"
export OUT
export WEBGPU_TEMPLATE="${WEBGPU_TEMPLATE:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.dlink.zip}"
export WEBGL_TEMPLATE="${WEBGL_TEMPLATE:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.dlink.webgl.zip}"
skip_export=0
rest=()
for a in "$@"; do
	if [[ "$a" == "--skip-export" ]]; then skip_export=1; else rest+=("$a"); fi
done
[[ "$skip_export" -eq 1 ]] || "$HERE/../web_renderer_modes/export.sh" ${GODOT_EDITOR_BIN:+"$GODOT_EDITOR_BIN"} || exit 1
exec xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$OUT" "${rest[@]}"
