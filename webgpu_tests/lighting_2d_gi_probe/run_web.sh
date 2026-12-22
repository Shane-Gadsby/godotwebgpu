#!/usr/bin/env bash
# 2D lighting phase 7 (board task 544): the radiance cascade GI probe on the web (WebGPU Forward+), in headed real-GPU system
# Chrome under Xvfb. Exports project/ with this tree's editor and nothreads web template, loads it, prints the same tables as
# run_native.sh and keeps result.json and a screenshot of the canvas in OUT. Hold the gpu lock around the Chrome part:
# the export needs none, so EXPORT_ONLY=1 stops after it (and prints the export folder).
#
#   run_web.sh [probe arguments]       e.g. --rounds 5 --reps 8   (query string "?rounds=5&reps=8" under the hood)
#   EDITOR_BIN, TEMPLATE_ZIP override the editor and the template, OUT the scratch folder, EXPORT=<folder> reuses an export.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE_ZIP:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.zip}"
OUT="${OUT:-$(mktemp -d)}"
if [[ -z "${EXPORT:-}" ]]; then
	[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR (set EDITOR_BIN)" >&2; exit 1; }
	[[ -f "$TEMPLATE" ]] || { echo "no template at $TEMPLATE (set TEMPLATE_ZIP)" >&2; exit 1; }
	rm -rf "$OUT/export" "$OUT/project" && mkdir -p "$OUT/export" "$OUT/config" "$OUT/data" "$OUT/cache"
	cp -r "$HERE/project" "$OUT/project"
	cat > "$OUT/project/export_presets.cfg" <<PRESET
[preset.0]

name="Web"
platform="Web"
runnable=true
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path=""
script_export_mode=2

[preset.0.options]

custom_template/debug="$TEMPLATE"
custom_template/release="$TEMPLATE"
variant/extensions_support=false
variant/thread_support=false
vram_texture_compression/for_desktop=true
vram_texture_compression/for_mobile=false
html/export_icon=false
html/canvas_resize_policy=1
PRESET
	export XDG_CONFIG_HOME="$OUT/config" XDG_DATA_HOME="$OUT/data" XDG_CACHE_HOME="$OUT/cache"
	"$EDITOR" --headless --path "$OUT/project" --import >/dev/null 2>&1 || true
	xvfb-run -a -s "-screen 0 1280x720x24" "$EDITOR" --rendering-driver vulkan --path "$OUT/project" --export-release "Web" "$OUT/export/index.html" >"$OUT/export.log" 2>&1
	[[ -f "$OUT/export/index.html" ]] || { echo "export produced no index.html (see $OUT/export.log)" >&2; exit 1; }
	EXPORT="$OUT/export"
fi
echo "export in $EXPORT"
[[ -n "${EXPORT_ONLY:-}" ]] && exit 0
query=""
while [[ $# -gt 1 ]]; do
	k="${1#--}"; query+="${query:+&}$k=$2"; shift 2
done
mkdir -p "$OUT/web"
cd "$HERE" && EXPORT_DIR="$EXPORT" OUT_DIR="$OUT/web" QUERY="$query" xvfb-run -a -s "-screen 0 1280x720x24" node run_web.mjs || { echo "FAIL the page did not finish"; exit 1; }
python3 -I "$HERE/summarize.py" "$OUT/web/result.json"
echo "results in $OUT/web"
