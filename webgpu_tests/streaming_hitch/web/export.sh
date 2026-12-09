#!/usr/bin/env bash
# Exports the streaming rig for the web (board task 158): ./export.sh <outdir> <section dir> [release|debug] [nothreads|threads]
# Run from a rig folder whose sections are generated (gen.gd); only <section dir> goes into the pack. The export runs
# from a throwaway copy, windowed under Xvfb on Vulkan so the shader baker runs as it does for a user.
# threads renders on the web render thread (variant/separate_render_thread); threads_main renders on the main thread,
# where measure_web.mjs can see the GPU calls (a worker's are out of its reach).
# EDITOR_BIN overrides the editor.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
RIG="$(cd "$HERE/.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
OUT="$(realpath -m "$1")"
SECDIR="$2"
KIND="${3:-release}"
THREADS="${4:-nothreads}"
SRC="${RIG_DIR:-$PWD}"
[[ -d "$SRC/$SECDIR" ]] || { echo "no $SRC/$SECDIR: generate sections first (gen.gd)" >&2; exit 1; }
SUFFIX=".nothreads"; TS=false
SRT=false
[[ "$THREADS" == threads ]] && { SUFFIX=""; TS=true; SRT=true; }
[[ "$THREADS" == threads_main ]] && { SUFFIX=""; TS=true; }
TPL="$ROOT/bin/godot.web.template_$KIND.wasm32$SUFFIX.zip"
[[ -f "$TPL" ]] || { echo "missing $TPL" >&2; exit 1; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp "$RIG/fly.gd" "$RIG/hud.gd" "$HERE/fly.tscn" "$HERE/project.godot" "$WORK/"
ln -s "$(realpath "$SRC/$SECDIR")" "$WORK/$SECDIR"
cat > "$WORK/export_presets.cfg" <<EOF
[preset.0]

name="Web"
platform="Web"
runnable=true
export_filter="all_resources"
include_filter=""
exclude_filter=""
script_export_mode=2

[preset.0.options]

custom_template/debug="$TPL"
custom_template/release="$TPL"
variant/extensions_support=false
variant/thread_support=$TS
variant/separate_render_thread=$SRT
vram_texture_compression/for_desktop=true
vram_texture_compression/for_mobile=false
html/canvas_resize_policy=2
EOF
"$EDITOR" --headless --path "$WORK" --import >/dev/null 2>&1 || true
rm -rf "$OUT"
mkdir -p "$OUT"
xvfb-run -a "$EDITOR" --path "$WORK" --rendering-driver vulkan --export-$KIND "Web" "$OUT/index.html" >"$OUT.export.log" 2>&1
[[ -f "$OUT/index.html" ]] || { echo "export produced no index.html (see $OUT.export.log)" >&2; exit 1; }
echo "exported ($KIND, $THREADS, $SECDIR) -> $OUT"
