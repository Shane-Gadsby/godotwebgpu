#!/usr/bin/env bash
# Input.set_custom_mouse_cursor with every kind of texture on the web (board task 515): an ImageTexture built in code, one made
# from an imported texture's image (Tuckr's setCursors), the imported texture itself, an AtlasTexture of it, a VRAM-compressed
# import, a shape set twice and a shape cleared before the read-back arrives. Exports project/ with the web template, loads it
# in headed real-GPU Chrome under Xvfb and checks the canvas's cursor for each shape (its pixels, hotspot) and that the console
# has no error. Needs the editor and the nothreads web template built from the same tree (the export is baked: an editor run
# under xvfb-run, never --headless). EDITOR_BIN and TEMPLATE_ZIP override them; OUT names the scratch folder (a temporary one by default; ~40 s).
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TIER="$ROOT/webgpu_tests/web_custom_cursor"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE_ZIP:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.zip}"
OUT="${OUT:-$(mktemp -d)}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "no template at $TEMPLATE" >&2; exit 1; }
rm -rf "$OUT" && mkdir -p "$OUT/export" "$OUT/config" "$OUT/data" "$OUT/cache"
cp -r "$TIER/project" "$OUT/project"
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
# An isolated editor config, so a test never touches the real settings.
export XDG_CONFIG_HOME="$OUT/config" XDG_DATA_HOME="$OUT/data" XDG_CACHE_HOME="$OUT/cache"
"$EDITOR" --headless --path "$OUT/project" --import >/dev/null 2>&1 || true
# The Vulkan editor under Xvfb bakes the shaders; --headless would skip the baker and leave a slow, unbaked export.
xvfb-run -a -s "-screen 0 1280x720x24" "$EDITOR" --rendering-driver vulkan --path "$OUT/project" --export-release "Web" "$OUT/export/index.html" >"$OUT/export.log" 2>&1
[[ -f "$OUT/export/index.html" ]] || { echo "export produced no index.html (see $OUT/export.log)" >&2; exit 1; }
cd "$TIER" && EXPORT_DIR="$OUT/export" exec xvfb-run -a -s "-screen 0 1280x720x24" node run.mjs "$@"
