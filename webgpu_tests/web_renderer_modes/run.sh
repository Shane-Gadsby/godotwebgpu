#!/usr/bin/env bash
# The Web export's renderer option (variant/renderer, webgpu_notes/TASKS.md 4.130) end to end: exports the fixture in
# each of its three modes from this tree's editor and release templates (export.sh), then runs every export in
# a real-GPU Chrome on a display of its own (run_modes.mjs): WebGPU, WebGL 2, and the fallback export with WebGPU
# available, absent, switched off, a software adapter, forced either way and lost while running, and on software
# WebGL. About 10 minutes with the shader bake.
# Usage: OUT=<scratch folder> run.sh [--browser chrome|firefox] [--only <scenario ids>]   (--skip-export reuses OUT)
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/../lib/silent.sh"
: "${OUT:?set OUT to a scratch folder}"
mkdir -p "$OUT"
skip_export=0
rest=()
for a in "$@"; do
	if [[ "$a" == "--skip-export" ]]; then skip_export=1; else rest+=("$a"); fi
done
[[ "$skip_export" -eq 1 ]] || "$HERE/export.sh" || exit 1
exec xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run_modes.mjs" --dir "$OUT" --shots "$OUT/shots" "${rest[@]}"
