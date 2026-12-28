#!/usr/bin/env bash
# The screen space effects that read depth, with MSAA, on the web against native Forward+ (board task 1159): on WebGPU
# they were given a blank depth texture in place of the MSAA resolve, and subsurface scattering stopped on skin.
#
#   webgpu_tests/msaa_depth_effects/run.sh [<scratch_dir>]     needs the editor and a WebGPU web template, a real GPU
#
# EDITOR_BIN and TEMPLATE override the binaries. Takes the GPU: hold `pb lock gpu` first. Under a minute after the export.
# Prints MSAA_DEPTH_EFFECTS OK / FAILED as its last line.
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# Keep this run's sound off the speakers (lib/silent.sh).
source "$HERE/../lib/silent.sh"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE:-$REPO/bin/godot.web.template_release.wasm32.nothreads.dlink.zip}"
SCRATCH="${1:-$(mktemp -d)}"
mkdir -p "$SCRATCH"
SCRATCH="$(cd "$SCRATCH" && pwd)"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "no web template at $TEMPLATE"; exit 1; }
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
if [[ -z "${MSAA_DEPTH_INNER:-}" ]]; then
	MSAA_DEPTH_INNER=1 exec xvfb-run -a -s "-screen 0 1920x1080x24" "$0" "$@"
fi

PROJECT="$SCRATCH/project"
OUT="$SCRATCH/export"
rm -rf "$PROJECT" "$OUT"
cp -r "$HERE/project" "$PROJECT"
mkdir -p "$OUT"
EXTENSIONS=false
[[ "$TEMPLATE" == *dlink* ]] && EXTENSIONS=true
cat > "$PROJECT/export_presets.cfg" <<PRESET
[preset.0]

name="WebGPU"
platform="Web"
runnable=true
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path="$OUT/index.html"
script_export_mode=1

[preset.0.options]

custom_template/debug=""
custom_template/release="$TEMPLATE"
variant/extensions_support=$EXTENSIONS
variant/thread_support=false
html/export_icon=false
html/canvas_resize_policy=0
PRESET
export XDG_CONFIG_HOME="$SCRATCH/xdg/config" XDG_DATA_HOME="$SCRATCH/xdg/data" XDG_CACHE_HOME="$SCRATCH/xdg/cache"
"$EDITOR" --headless --path "$PROJECT" --import >/dev/null 2>&1 || true
"$EDITOR" --rendering-driver vulkan --path "$PROJECT" --export-release "WebGPU" "$OUT/index.html" >"$SCRATCH/export.log" 2>&1
[[ -f "$OUT/index.wasm" ]] || { echo "no export (see $SCRATCH/export.log)"; echo "MSAA_DEPTH_EFFECTS FAILED"; exit 1; }
"$EDITOR" --path "$PROJECT" --rendering-driver vulkan --resolution 640x360 --fixed-fps 60 >"$SCRATCH/native.log" 2>&1
node "$HERE/web_check.mjs" "$OUT" "$SCRATCH" >"$SCRATCH/web.log" 2>&1 || { cat "$SCRATCH/web.log"; echo "MSAA_DEPTH_EFFECTS FAILED"; exit 1; }
failed=0
# The native pictures, for a look beside the web ones.
sed -n 's/^IMG \([a-z0-9_]*\) \(.*\)$/\1 \2/p' "$SCRATCH/native.log" | while read -r name data; do base64 -d <<<"$data" >"$SCRATCH/native_$name.png"; done
grep -q "^GPU_ERRORS 0" "$SCRATCH/web.log" || { grep -A5 "^GPU_ERRORS" "$SCRATCH/web.log"; failed=1; }
if grep -q "declares a depth texture" "$SCRATCH/web.log"; then
	echo "FAIL: an effect was given a blank depth texture:"
	grep "declares a depth texture" "$SCRATCH/web.log" | sort | uniq -c | head -20
	failed=1
fi
python3 -I "$HERE/check.py" "$SCRATCH/native.log" "$SCRATCH/web.log" || failed=1
[[ $failed == 0 ]] || exit 1
