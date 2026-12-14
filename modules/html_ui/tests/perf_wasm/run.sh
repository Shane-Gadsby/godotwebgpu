#!/usr/bin/env bash
# Gate G3 in wasm (webgpu_notes/TASKS.md 2.92): times a cold style + layout pass and edits of a ~1,200 element page and of a
# 2,000 row list inside the engine, natively (headless editor binary) and in a web export in headed system Chrome on the real
# GPU under xvfb-run (the browser-gpu procedure's harness).
#   ./run.sh [--native-only] [--out <dir>]
# Environment: EDITOR_BIN (default bin/godot.linuxbsd.editor.x86_64), TEMPLATE_ZIP (default
# bin/godot.web.template_release.wasm32.nothreads.zip, build: see README.md), SCRATCH (default a fresh /tmp dir),
# PB (the pb CLI, used to fetch the browser harness).
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE_ZIP:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.zip}"
PB="${PB:-/media/media-server-storage/servers/project-boards/bin/pb}"
NATIVE_ONLY=0
OUT=""
while [[ $# -gt 0 ]]; do
	case "$1" in
		--native-only) NATIVE_ONLY=1 ;;
		--out) OUT="$2"; shift ;;
		*) echo "unknown argument $1" >&2; exit 2 ;;
	esac
	shift
done
WORK="${SCRATCH:-$(mktemp -d)}"
OUT="${OUT:-$WORK/results}"
mkdir -p "$WORK" "$OUT"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }

# A throwaway copy of the project: the editor writes .godot into it.
PROJ="$WORK/project"
rm -rf "$PROJ"
cp -r "$HERE/project" "$PROJ"
"$EDITOR" --headless --path "$PROJ" --import >/dev/null 2>&1 || true

echo "== native (headless, $(basename "$EDITOR"))"
"$EDITOR" --headless --path "$PROJ" 2>/dev/null | sed -n 's/^PERF_RESULT //p' > "$OUT/native.json"
[[ -s "$OUT/native.json" ]] || { echo "the native run printed no PERF_RESULT" >&2; exit 1; }

if [[ "$NATIVE_ONLY" == 0 ]]; then
	[[ -f "$TEMPLATE" ]] || { echo "no web template at $TEMPLATE (README.md says how to build it)" >&2; exit 1; }
	sed -i "s|@TEMPLATE@|$TEMPLATE|g" "$PROJ/export_presets.cfg"
	echo "== web export"
	rm -rf "$WORK/web"
	mkdir -p "$WORK/web"
	xvfb-run -a "$EDITOR" --path "$PROJ" --rendering-driver vulkan --export-release "Web" "$WORK/web/index.html" >"$WORK/export.log" 2>&1
	[[ -f "$WORK/web/index.html" ]] || { echo "export produced no index.html (see $WORK/export.log)" >&2; exit 1; }
	HARNESS="$WORK/chrome/chrome-harness.mjs"
	if [[ ! -f "$HARNESS" ]]; then
		"$PB" proc browser-gpu --files "$WORK/chrome" >/dev/null || { echo "cannot fetch the browser harness with pb" >&2; exit 1; }
	fi
	echo "== Chrome, real GPU, headed under xvfb-run"
	HARNESS_HIDDEN_DISPLAY=1 xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run_chrome.mjs" "$HARNESS" "$WORK/web" "$OUT/web.json" >/dev/null || { echo "the Chrome run failed" >&2; exit 1; }
fi

python3 "$HERE/table.py" "$OUT"
echo "results in $OUT"
