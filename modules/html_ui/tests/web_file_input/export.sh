#!/usr/bin/env bash
# Exports the web file input test project (project/) to out/ with a nothreads web template, for run_tests.mjs.
#
#   ./export.sh                      # editor bin/godot.linuxbsd.editor.x86_64, template
#                                    # bin/godot.web.template_release.wasm32.nothreads.zip of this checkout
#   EDITOR_BIN=... TEMPLATE_ZIP=... ./export.sh
#
# Builds nothing: build the template first (scons platform=web target=template_release dlink_enabled=no webgpu=yes
# opengl3=no threads=no). The project is copied to out/project first, so the checked-in files never hold a local path.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/../../../.." && pwd)"
editor="${EDITOR_BIN:-$root/bin/godot.linuxbsd.editor.x86_64}"
template="${TEMPLATE_ZIP:-$root/bin/godot.web.template_release.wasm32.nothreads.zip}"
[ -x "$editor" ] || { echo "no editor at $editor (set EDITOR_BIN)" >&2; exit 66; }
[ -f "$template" ] || { echo "no web template at $template (set TEMPLATE_ZIP)" >&2; exit 66; }
out="$here/out"
rm -rf "$out"
mkdir -p "$out/project" "$out/site"
cp -r "$here/project/." "$out/project/"
cat > "$out/project/export_presets.cfg" <<PRESET
[preset.0]

name="Web"
platform="Web"
runnable=true
dedicated_server=false
custom_features=""
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path=""
script_export_mode=2

[preset.0.options]

shader_baker/allow_unbaked=true
custom_template/debug="$template"
custom_template/release="$template"
variant/extensions_support=false
variant/thread_support=false
vram_texture_compression/for_desktop=true
vram_texture_compression/for_mobile=false
html/export_icon=false
html/custom_html_shell=""
html/head_include=""
html/canvas_resize_policy=2
html/focus_canvas_on_start=true
html/experimental_virtual_keyboard=true
progressive_web_app/enabled=false
PRESET
"$editor" --headless --path "$out/project" --import >/dev/null 2>&1 || true
"$editor" --headless --path "$out/project" --export-release Web "$out/site/index.html"
ls "$out/site"
