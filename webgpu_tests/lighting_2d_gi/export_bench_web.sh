#!/usr/bin/env bash
# Exports bench/ as a web build for the browser cost job (bench_web_job.json, run_bench_web.mjs): export_bench_web.sh <out folder>.
# EDITOR_BIN and TEMPLATE_ZIP override the editor and the template (build both from this tree, the shaders are baked). No lock needed.
# WEBGL=1 exports with Compatibility (WebGL 2) from a WebGL 2 template zip (board task 919).
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE_ZIP:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.dlink.zip}"
OUT="${1:?usage: export_bench_web.sh <out folder>}"
rm -rf "$OUT/export" "$OUT/project" && mkdir -p "$OUT/export" "$OUT/config" "$OUT/data" "$OUT/cache"
cp -r "$HERE/bench" "$OUT/project"
[[ -z "${WEBGL:-}" ]] || sed -i 's|^renderer/rendering_method="forward_plus"|&\nrenderer/rendering_method.web="gl_compatibility"|' "$OUT/project/project.godot"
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
echo "export in $OUT/export"
