#!/usr/bin/env bash
# The scene grading chart (run.sh, board task 1109) in web exports on real-GPU Chrome: WebGPU (Forward+) and WebGL 2
# (Compatibility). Each case is screenshotted and checked against the numpy reference, and the neutral case must equal
# the ungraded one bit for bit.
#
#   webgpu_tests/scene_grading/web.sh [<scratch dir>]
#
# Needs the editor and the release nothreads web templates (dlink for WebGPU, plain "webgl" for WebGL 2). Holds no GPU
# lock itself. Prints SCENE_GRADING_WEB OK or FAILED as its last line.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE:-$REPO/bin/godot.web.template_release.wasm32.nothreads.dlink.zip}"
WEBGL_TEMPLATE="${WEBGL_TEMPLATE:-$REPO/bin/godot.web.template_release.wasm32.nothreads.webgl.zip}"
SCRATCH="${1:-$(mktemp -d)}"
mkdir -p "$SCRATCH"
SCRATCH="$(cd "$SCRATCH" && pwd)"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }
[[ -f "$TEMPLATE" && -f "$WEBGL_TEMPLATE" ]] || { echo "no web templates"; exit 1; }
if [[ -z "${SG_IN_XVFB:-}" ]]; then
	SG_IN_XVFB=1 exec xvfb-run -a -s "-screen 0 1280x800x24" "$0" "$SCRATCH"
fi
status=0
for renderer in webgpu webgl; do
	PROJECT="$SCRATCH/project_$renderer"
	OUT="$SCRATCH/export_$renderer"
	rm -rf "$PROJECT" "$OUT" "$SCRATCH/shots_$renderer"
	cp -r "$HERE/project" "$PROJECT"
	mkdir -p "$OUT"
	python3 "$HERE/model.py" gen "$PROJECT"
	if [[ $renderer == webgpu ]]; then index=0; main="$TEMPLATE"; else index=1; main="$WEBGL_TEMPLATE"; fi
	cat >"$PROJECT/export_presets.cfg" <<PRESET
[preset.0]

name="Web"
platform="Web"
runnable=true
export_filter="all_resources"
include_filter="cases.json"
export_path="$OUT/index.html"

[preset.0.options]

custom_template/release="$main"
custom_template/webgl_release="$WEBGL_TEMPLATE"
variant/renderer=$index
variant/thread_support=false
variant/extensions_support=$([[ $renderer == webgpu ]] && echo true || echo false)
html/canvas_resize_policy=1
PRESET
	"$EDITOR" --headless --path "$PROJECT" --import >/dev/null 2>&1 || true
	timeout 600 "$EDITOR" --rendering-driver vulkan --path "$PROJECT" --export-release "Web" "$OUT/index.html" >"$SCRATCH/export_$renderer.log" 2>&1
	[[ -f "$OUT/index.wasm" ]] || { echo "no export in $OUT (see $SCRATCH/export_$renderer.log)"; status=1; continue; }
	echo "== $renderer"
	node "$HERE/web_check.mjs" --dir "$OUT" --renderer $renderer --cases "$PROJECT/cases.json" --out "$SCRATCH/shots_$renderer" || { status=1; continue; }
	python3 "$HERE/model.py" check-png "$PROJECT/cases.json" "$SCRATCH/shots_$renderer" $([[ $renderer == webgl ]] && echo --webgl) | grep -E "FAIL|checked|bit for bit"
	[[ ${PIPESTATUS[0]} == 0 ]] || status=1
done
if [[ $status == 0 ]]; then echo "SCENE_GRADING_WEB OK"; else echo "SCENE_GRADING_WEB FAILED"; exit 1; fi
