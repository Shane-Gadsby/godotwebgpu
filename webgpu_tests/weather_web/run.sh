#!/usr/bin/env bash
# Weather3D and wet surfaces on the web (TASKS.md 2.88, board task 152): the weather module is in the web template, the
# scene shader's wetness term and its binding-44 puddle mask are compiled in only for a project that uses the weather
# (RendererRD::SceneFeatureTextures::WEATHER, 4.122), and the result is the native Vulkan result.
#
#   webgpu_tests/weather_web/run.sh [<scratch_dir>]       needs the editor and the release nothreads web template, a real GPU
#
# 1. exports project/ (a road, a dozen-texture material on the buildings, Weather3D) and a control, project_noweather/
#    (the same scene with every weather line removed), both with the shader baker, under Xvfb
# 2. the gate, both ways: the exported setting rendering/webgpu/scene_feature_textures names Weather only for the first
#    (read back in Chrome); weather_mask_texture is in the first's baked scene shader and not in the control's
# 3. real-GPU Chrome runs both with no WebGPU validation error and reports the largest fragment stage texture count
# 4. native vs web stills (dry, wet, puddles), written as scratch/shots/<mode>_native_left_web_right.png
# Takes the GPU: hold the lease / `pb lock gpu` first. Prints WEATHER_WEB OK / WEATHER_WEB FAILED as its last line.
set -uo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE:-$REPO/bin/godot.web.template_release.wasm32.nothreads.zip}"
SCRATCH="${1:-$(mktemp -d)}"
mkdir -p "$SCRATCH"
SCRATCH="$(cd "$SCRATCH" && pwd)"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "no web template at $TEMPLATE"; exit 1; }
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
if [[ -z "${WEATHER_WEB_INNER:-}" ]]; then
	WEATHER_WEB_INNER=1 exec xvfb-run -a -s "-screen 0 1920x1080x24" "$0" "$@"
fi
failed=0
fail() { echo "FAIL: $*"; failed=1; }

export_project() { # <name> <project dir> <out dir>
	local out="$3"
	mkdir -p "$out"
	cat > "$2/export_presets.cfg" <<PRESET
[preset.0]

name="WebGPU"
platform="Web"
runnable=true
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path="$out/index.html"
script_export_mode=1

[preset.0.options]

custom_template/debug=""
custom_template/release="$TEMPLATE"
variant/extensions_support=false
variant/thread_support=false
html/export_icon=false
html/canvas_resize_policy=2
PRESET
	"$EDITOR" --headless --path "$2" --import >/dev/null 2>&1 || true
	"$EDITOR" --rendering-driver vulkan --path "$2" --export-release "WebGPU" "$out/index.html" >"$SCRATCH/export_$1.log" 2>&1 || fail "export $1 (see $SCRATCH/export_$1.log)"
	[[ -f "$out/index.wasm" ]] || { echo "no export in $out"; echo "WEATHER_WEB FAILED"; exit 1; }
}

W="$SCRATCH/project"
N="$SCRATCH/project_noweather"
rm -rf "$W" "$N" "$SCRATCH/export_weather" "$SCRATCH/export_noweather"
cp -r "$HERE/project" "$W"
cp -r "$HERE/project" "$N"
sed -i '/#W$/d' "$N/main.gd"
rm -f "$N/rainy.tres"
grep -rIl "Weather3D\|WeatherPreset" "$N" --exclude=export_presets.cfg && fail "the control project still names the weather"
export_project weather "$W" "$SCRATCH/export_weather"
export_project noweather "$N" "$SCRATCH/export_noweather"

# The gate: what the export wrote into the project, and what the baked shaders hold.
for v in weather noweather; do
	if grep -rlaq "weather_mask_texture" "$SCRATCH/export_$v"; then echo "$v: the baked scene shader has weather_mask_texture"; else echo "$v: no weather_mask_texture in any exported file"; fi
done
grep -rlaq "weather_mask_texture" "$SCRATCH/export_weather" || fail "the weather export holds no scene shader with the weather mask (setting not injected, or the baker did not see it)"
grep -rlaq "weather_mask_texture" "$SCRATCH/export_noweather" && fail "the control export's scene shader has weather_mask_texture: the gate is open without weather"

mkdir -p "$SCRATCH/shots"
for v in weather noweather; do
	out="$(node "$HERE/web_check.mjs" --dir "$SCRATCH/export_$v" --query "?mode=dry" --wait FROZEN 2>&1)"
	echo "== $v (web)"; echo "$out"
	grep -q "^errors 0" <<<"$out" || fail "$v: errors in Chrome"
done
grep -q "WEATHER mode=dry supported=true setting=4" <(node "$HERE/web_check.mjs" --dir "$SCRATCH/export_weather" --query "?mode=dry" --wait FROZEN 2>&1) || fail "the weather export does not report supported=true setting=4"
nat="$("$EDITOR" --path "$W" --rendering-driver vulkan --resolution 1280x720 --fixed-fps 60 -- --mode=dry --out="$SCRATCH/shots" 2>&1)"
grep -q "SHADER ERROR" <<<"$nat" && fail "native shader error"
for m in dry wet puddles; do
	"$EDITOR" --path "$W" --rendering-driver vulkan --resolution 1280x720 --fixed-fps 60 -- --mode=$m --out="$SCRATCH/shots" >"$SCRATCH/native_$m.log" 2>&1
	grep -q "SHADER ERROR" "$SCRATCH/native_$m.log" && fail "native $m: shader error"
	node "$HERE/web_check.mjs" --dir "$SCRATCH/export_weather" --query "?mode=$m" --wait FROZEN --png "$SCRATCH/shots/web_$m.png" >"$SCRATCH/web_$m.log" 2>&1 || fail "web $m (see $SCRATCH/web_$m.log)"
	if command -v convert >/dev/null && [[ -f "$SCRATCH/shots/native_$m.png" && -f "$SCRATCH/shots/web_$m.png" ]]; then
		convert "$SCRATCH/shots/native_$m.png" "$SCRATCH/shots/web_$m.png" +append "$SCRATCH/shots/${m}_native_left_web_right.png"
	fi
done
if [[ $failed = 0 ]]; then echo "WEATHER_WEB OK"; else echo "WEATHER_WEB FAILED"; exit 1; fi
