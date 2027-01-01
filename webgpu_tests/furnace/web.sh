#!/usr/bin/env bash
# The furnace (project/furnace.gd) exported for the web with diffuse energy preservation on, run in a real-GPU Chrome
# on a display of its own, as WebGPU (Forward+) and as WebGL 2 (Compatibility).
#
#   OUT=<scratch folder> ./web.sh [editor]
#
# WEBGPU_TEMPLATE and WEBGL_TEMPLATE name the web export templates (default: this tree's no-thread ones).
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
source "$HERE/../lib/silent.sh"
: "${OUT:?set OUT to a scratch folder}"
mkdir -p "$OUT"
OUT="$(cd "$OUT" && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WEBGPU_ZIP="${WEBGPU_TEMPLATE:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.zip}"
WEBGL_ZIP="${WEBGL_TEMPLATE:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.webgl.zip}"
for f in "$GODOT" "$WEBGPU_ZIP" "$WEBGL_ZIP"; do
    [[ -e "$f" ]] || { echo "web.sh: $f not found (build it first)"; exit 1; }
done
P="$OUT/project"
rm -rf "$P" "$OUT/webgpu" "$OUT/webgl" "$OUT/xdg"
mkdir -p "$OUT/webgpu" "$OUT/webgl" "$OUT/xdg"
cp -r "$HERE/project" "$P"
printf '\n[rendering]\n\nshading/diffuse_energy_preservation=true\n' >> "$P/project.godot"
preset() { # <index> <name> <variant/renderer> <template>
    printf '[preset.%s]\nname="%s"\nplatform="Web"\nrunnable=true\nexport_filter="all_resources"\nexport_path=""\ninclude_filter=""\nexclude_filter=""\n\n' "$1" "$2"
    printf '[preset.%s.options]\n' "$1"
    printf 'custom_template/release="%s"\ncustom_template/webgl_release="%s"\n' "$4" "$WEBGL_ZIP"
    printf 'variant/renderer=%s\nvariant/thread_support=false\nshader_baker/enabled=true\n' "$3"
    # A dlink template is exported with extension support.
    [[ "$4" == *.dlink.* ]] && printf 'variant/extensions_support=true\n'
    printf '\n'
}
{
    preset 0 webgpu 0 "$WEBGPU_ZIP"
    preset 1 webgl 1 "$WEBGL_ZIP"
} > "$P/export_presets.cfg"
run_editor() { # <log> <args...>
    local log="$1"
    shift
    XDG_DATA_HOME="$OUT/xdg/data" XDG_CONFIG_HOME="$OUT/xdg/config" XDG_CACHE_HOME="$OUT/xdg/cache" \
        timeout 600 xvfb-run -a -s "-screen 0 1280x720x24" "$GODOT" --audio-driver Dummy --path "$P" "$@" > "$log" 2>&1
}
run_editor "$OUT/import.log" --import --headless || true
for mode in webgpu webgl; do
    run_editor "$OUT/export_$mode.log" --export-release "$mode" "$OUT/$mode/index.html"
    [[ -f "$OUT/$mode/index.html" ]] || { echo "FAIL $mode: not exported (log $OUT/export_$mode.log)"; exit 1; }
done
exec xvfb-run -a -s "-screen 0 1920x1080x24" node "$HERE/web.mjs" "$OUT"
