#!/usr/bin/env bash
# 2D lighting pixel tests on the web (board tasks 538 and 537): exports project/ with this tree's editor and nothreads web template,
# renders every run in headed real-GPU Chrome under Xvfb (WebGPU Forward+) and compares the images with the native Forward+
# references (refs/forward_plus: a mean and a maximum bound, two GPUs round differently), the relations between runs and the
# lights-dropped count (check.py --web). Needs the editor and the template built from the same tree (the export is baked: an editor
# run under xvfb-run, never --headless). EDITOR_BIN and TEMPLATE_ZIP override them; OUT names the scratch folder (~1 min).
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE_ZIP:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.zip}"
OUT="${OUT:-$(mktemp -d)}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "no template at $TEMPLATE" >&2; exit 1; }
rm -rf "$OUT/export" "$OUT/render" "$OUT/project" && mkdir -p "$OUT/export" "$OUT/config" "$OUT/data" "$OUT/cache"
cp -r "$HERE/project" "$OUT/project"
# WEBGL=1: the Compatibility renderer (WebGL 2), from a template built with opengl3=yes, against its own native references.
refs=forward_plus
if [[ -n "${WEBGL:-}" ]]; then
	refs=compatibility
	printf '\n[rendering]\n\nrenderer/rendering_method.web="gl_compatibility"\n' >>"$OUT/project/project.godot"
fi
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
$( [[ -z "${WEBGL:-}" ]] || printf 'custom_template/webgl_debug="%s"\ncustom_template/webgl_release="%s"\nvariant/renderer=1' "$TEMPLATE" "$TEMPLATE" )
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
cd "$HERE" && EXPORT_DIR="$OUT/export" RENDER_DIR="$OUT/render" xvfb-run -a -s "-screen 0 1280x720x24" node run_web.mjs || { echo "FAIL the page rendered with console errors"; exit 1; }
status=0
python3 -I "$HERE/check.py" "$OUT/render" --refs "$HERE/refs/$refs" --web ${WEBGL:+--web-mean 1.0} || status=1
if [[ -z "${ONLY:-}" ]]; then
	warned=$(python3 -I -c "import json,sys; print(len(json.load(open('$OUT/render/console.json'))['warnings']))")
	if [[ "$warned" == 1 ]]; then echo "PASS dropped-light warning: printed once"; else echo "FAIL dropped-light warning: printed $warned times (want 1)"; status=1; fi
	tile_warned=$(python3 -I -c "import json,sys; print(len(json.load(open('$OUT/render/console.json'))['tileWarnings']))")
	if [[ "$tile_warned" == 1 ]]; then echo "PASS tile-overflow warning: printed once"; else echo "FAIL tile-overflow warning: printed $tile_warned times (want 1)"; status=1; fi
fi
echo "renders in $OUT/render"
exit $status
