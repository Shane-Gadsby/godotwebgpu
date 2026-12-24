#!/usr/bin/env bash
# Exports the docs playground's engine half (this folder) as static files for the documentation site.
#
#   modules/html_ui/playground/export.sh <web template zip> <output folder> [editor binary]
#
# The template is the WebGL 2 one, built without 3D and the fork's other big modules (the docs site is static files, and a
# visitor needs no WebGPU browser):
#   scons platform=web target=template_release webgpu=no opengl3=yes threads=no dlink_enabled=no disable_3d=yes \
#       module_raycast_enabled=no module_box3d_physics_enabled=no module_metahuman_enabled=no module_terrain_enabled=no \
#       module_jolt_physics_enabled=no
# -> bin/godot.web.template_release.wasm32.nothreads.webgl.zip
# The editor is this tree's (bin/godot.linuxbsd.editor.x86_64). The output folder gets index.html, index.js, index.wasm,
# index.pck and the audio worklets; the docs site keeps them in _static/playground/engine/. Nothing is installed anywhere.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
template=$(readlink -f "${1:?usage: export.sh <web template zip> <output folder> [editor binary]}")
out=$(mkdir -p "${2:?usage: export.sh <web template zip> <output folder> [editor binary]}" && cd "$2" && pwd)
editor=${3:-$here/../../../bin/godot.linuxbsd.editor.x86_64}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/project"
cp "$here"/project.godot "$here"/main.tscn "$here"/main.gd "$here"/shell.html "$work/project/"
sed "s|@TEMPLATE@|$template|g" "$here/export_presets.template" >"$work/project/export_presets.cfg"
export XDG_CONFIG_HOME=$work/config XDG_DATA_HOME=$work/data XDG_CACHE_HOME=$work/cache
"$editor" --headless --path "$work/project" --import >/dev/null 2>&1 || true
mkdir "$work/site"
"$editor" --headless --path "$work/project" --export-release Web "$work/site/index.html" >"$work/export.log" 2>&1 || { cat "$work/export.log"; exit 1; }
[ -f "$work/site/index.wasm" ] || { cat "$work/export.log"; echo "the export made no index.wasm" >&2; exit 1; }
rm -f "$work/site"/*.png "$work/site"/*.manifest.json 2>/dev/null || true
rm -f "$out"/*.html "$out"/*.js "$out"/*.wasm "$out"/*.pck
cp "$work/site"/* "$out"/
ls -l "$out"
