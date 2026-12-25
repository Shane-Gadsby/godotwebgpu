#!/usr/bin/env bash
# Exports the load-ramp benchmark project (webgpu_tests/benchmark/godot/load_ramp) as a WebGL 2 (Compatibility) web export,
# from a WebGL 2 template zip, with this tree's (or the given) editor. The page takes ?ramps=<ramp>&fixed_n=<N> to draw N
# units of one ramp forever (see ramp.gd), which is what the gl_perf scripts load.
#
# PROJECT_DIR=<godot project> exports another project (default the load ramp), its web renderer forced to gl_compatibility.
# Usage: export.sh <webgl template zip> <out dir> [editor binary]
# With OFFICIAL=1 the preset is the one an official Godot editor reads (no fork options): the stock WebGL template as a
# RESIZE_POLICY sets html/canvas_resize_policy (default 1). EXTRA_OPTS holds more preset lines (option=value).
# baseline, e.g. export.sh ~/.local/share/godot/export_templates/4.8.stable/web_nothreads_release.zip <out> <official editor>.
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
TEMPLATE="$(realpath "${1:?template zip}")"
OUT="${2:?out dir}"
GODOT="${3:-${GODOT_EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}}"
[[ -x "$GODOT" ]] || { echo "export.sh: editor $GODOT not found"; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "export.sh: template $TEMPLATE not found"; exit 1; }
rm -rf "$OUT"
mkdir -p "$OUT/site" "$OUT/xdg/data" "$OUT/xdg/config" "$OUT/xdg/cache" "$OUT/project"
P="$OUT/project"
SRC="${PROJECT_DIR:-$ROOT/webgpu_tests/benchmark/godot/load_ramp}"
cp -r "$SRC"/. "$P/"
rm -f "$P/export_presets.cfg"
sed -i '/^BenchmarkProfiler=/d' "$P/project.godot"
if grep -q '^renderer/rendering_method.web=' "$P/project.godot"; then
	sed -i 's|^renderer/rendering_method.web=.*|renderer/rendering_method.web="gl_compatibility"|' "$P/project.godot"
else
	sed -i 's|^\[rendering\]|[rendering]\nrenderer/rendering_method.web="gl_compatibility"|' "$P/project.godot"
fi
FORK_OPTS=$'variant/renderer=1\nshader_warmup/compile_shaders_while_loading=false'
[[ "${OFFICIAL:-0}" == 1 ]] && FORK_OPTS=''
cat >"$P/export_presets.cfg" <<PRESET
[preset.0]

name="web"
platform="Web"
runnable=true
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path=""

[preset.0.options]

custom_template/debug="$TEMPLATE"
custom_template/release="$TEMPLATE"
$( [[ "${OFFICIAL:-0}" == 1 ]] || printf 'custom_template/webgl_debug="%s"\ncustom_template/webgl_release="%s"\n' "$TEMPLATE" "$TEMPLATE" )
$FORK_OPTS
variant/extensions_support=false
variant/thread_support=false
vram_texture_compression/for_desktop=true
vram_texture_compression/for_mobile=false
html/export_icon=false
html/canvas_resize_policy=${RESIZE_POLICY:-1}
html/focus_canvas_on_start=true
progressive_web_app/enabled=false
${EXTRA_OPTS:-}
PRESET
export XDG_DATA_HOME="$OUT/xdg/data" XDG_CONFIG_HOME="$OUT/xdg/config" XDG_CACHE_HOME="$OUT/xdg/cache"
"$GODOT" --headless --path "$P" --import >"$OUT/import.log" 2>&1 || true
"$GODOT" --headless --path "$P" --export-release web "$OUT/site/index.html" >"$OUT/export.log" 2>&1
[[ -f "$OUT/site/index.html" ]] || { echo "export failed, see $OUT/export.log"; exit 1; }
rm -rf "$P/.godot"
echo "exported $OUT/site ($(basename "$TEMPLATE"))"
