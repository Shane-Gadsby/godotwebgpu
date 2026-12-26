#!/usr/bin/env bash
# Block-compressed texture uploads (webgpu_notes/TASKS.md 4.144, upstream PR #126335), native Vulkan and real-GPU Chrome
# under Xvfb, about 30 s:
#   - native: a 2048x2048 BC1, BC3 and BC7 texture with mipmaps comes back byte for byte after texture_create() and
#     texture_update(), and its upload takes at most twice its size on top (it took 4 times);
#   - web: a compressed Texture2DArray without mipmaps draws the same picture as natively (every layer but the first
#     was black or garbage).
# Needs xvfb-run, Chrome, npm install in ../forward_plus, and an editor and web template built from this tree.
# Usage: run.sh [godot editor binary]   TEMPLATE=<zip> picks the web template; KEEP=1 keeps the scratch folder.
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$HERE/../lib/silent.sh"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.zip}"
[[ -x "$GODOT" && -f "$TEMPLATE" ]] || { echo "FAIL: needs $GODOT and $TEMPLATE"; exit 1; }
WORK="$(mktemp -d)"
if [[ -n "${KEEP:-}" ]]; then echo "Scratch folder: $WORK"; else trap 'rm -rf "$WORK"' EXIT; fi
export XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" XDG_CACHE_HOME="$WORK/cache"
mkdir -p "$WORK/project" "$WORK/web" "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME"
cp "$HERE"/{main.gd,main.tscn,project.godot} "$WORK/project/"
cat > "$WORK/project/export_presets.cfg" << PRESET
[preset.0]
name="Web"
platform="Web"
runnable=true
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path=""
[preset.0.options]
shader_baker/allow_unbaked=true
custom_template/release="$TEMPLATE"
variant/extensions_support=false
variant/thread_support=false
PRESET

fail=0
timeout 60 "$GODOT" --headless --path "$WORK/project" --import > "$WORK/import.log" 2>&1
timeout 60 xvfb-run -a -s "-screen 0 1280x720x24" "$GODOT" --path "$WORK/project" --rendering-method forward_plus > "$WORK/native.log" 2>&1
grep -E "^(ADAPTER|CHECK|PICTURE)|ERROR" "$WORK/native.log"
grep -q "^DONE 0" "$WORK/native.log" || { echo "FAIL: native run"; fail=1; }

timeout 60 "$GODOT" --headless --path "$WORK/project" --export-release Web "$WORK/web/index.html" > "$WORK/export.log" 2>&1
timeout 90 xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run_web.mjs" "$WORK/web" > "$WORK/web.log" 2>&1
cat "$WORK/web.log"
if [[ "$(grep -c '^PICTURE' "$WORK/native.log")" == 3 ]] && diff <(grep '^PICTURE' "$WORK/native.log") <(grep '^PICTURE' "$WORK/web.log") > /dev/null; then
	echo "ok: the web draws the arrays as native does"
else
	echo "FAIL: the web draws a compressed array differently from native"
	fail=1
fi
[[ $fail == 0 ]] && echo "PASS"
exit $fail
