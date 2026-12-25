#!/usr/bin/env bash
# Exports the fixture project in each of the Web export's three renderers (variant/renderer, webgpu_notes/TASKS.md 4.130):
#   <out>/webgpu    "WebGPU"
#   <out>/webgl     "WebGL 2 (Compatibility)"
#   <out>/fallback  "WebGPU with WebGL 2 fallback"
#   <out>/fallback_start  the same behind a start button that prefetches
# from the editor and the two no-thread, no-extension release templates of THIS tree (bin/), never from an installed
# editor or an installed template folder: the scratch XDG folders keep the editor's settings and templates out of the
# user's. A windowed editor under Xvfb (Vulkan), because the shader baker of the WebGPU half needs a RenderingDevice.
# Usage: OUT=<out dir> export.sh [editor binary]    Needs xvfb-run and the editor and both templates built in bin/.
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
: "${OUT:?set OUT to the folder the exports go in}"
mkdir -p "$OUT"
OUT="$(cd "$OUT" && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WEBGPU_ZIP="${WEBGPU_TEMPLATE:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.zip}"
WEBGL_ZIP="${WEBGL_TEMPLATE:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.webgl.zip}"
for f in "$GODOT" "$WEBGPU_ZIP" "$WEBGL_ZIP"; do
	[[ -e "$f" ]] || { echo "export.sh: $f not found (build it first)"; exit 1; }
done
source "$HERE/../lib/silent.sh"

P="$OUT/project"
rm -rf "$P" "$OUT/webgpu" "$OUT/webgl" "$OUT/fallback" "$OUT/fallback_start" "$OUT/xdg"
mkdir -p "$P" "$OUT/xdg/data" "$OUT/xdg/config" "$OUT/xdg/cache"
cp "$HERE"/project/* "$P/"
python3 -I - "$P/tex.png" << 'PY'
import sys
from PIL import Image
img = Image.new("RGB", (256, 256))
for y in range(256):
    for x in range(256):
        img.putpixel((x, y), (x, y, 255 - ((x // 32 + y // 32) % 2) * 160))
img.save(sys.argv[1])
PY
printf '[remap]\nimporter="texture"\ntype="CompressedTexture2D"\n[params]\ncompress/mode=2\nmipmaps/generate=true\n' > "$P/tex.png.import"

preset() { # <index> <name> <variant/renderer> <main template> <webgl template>
	printf '[preset.%s]\nname="%s"\nplatform="Web"\nrunnable=true\nexport_filter="all_resources"\nexport_path=""\ninclude_filter=""\nexclude_filter=""\n\n' "$1" "$2"
	printf '[preset.%s.options]\n' "$1"
	printf 'custom_template/debug="%s"\ncustom_template/release="%s"\n' "$4" "$4"
	printf 'custom_template/webgl_debug="%s"\ncustom_template/webgl_release="%s"\n' "$5" "$5"
	printf 'variant/renderer=%s\nvariant/extensions_support=false\nvariant/thread_support=false\n' "$3"
	printf 'vram_texture_compression/for_desktop=true\nvram_texture_compression/for_mobile=true\n'
	printf 'vram_texture_compression/separate_packs=true\nshader_baker/enabled=true\nhtml/export_icon=false\n'
	# SHADER_WARMUP=1 turns "Compile shaders while loading" on in every preset (board task 382): the WebGL 2 half of the fallback
	# export compiles its list before the first frame, and the WebGPU modes ignore the option.
	[[ "${SHADER_WARMUP:-0}" == 1 ]] && printf 'shader_warmup/compile_shaders_while_loading=true\nshader_warmup/record_scenes=true\n'
	# Only the WebGL 2 export asks for the low-power GPU (html/power_preference), so run_modes.mjs sees the option arrive.
	[[ "$2" == webgl ]] && printf 'html/power_preference=1\n'
	printf 'html/start_button/enabled=%s\nhtml/start_button/preload=true\n\n' "${6:-false}"
}
{
	preset 0 webgpu 0 "$WEBGPU_ZIP" "$WEBGL_ZIP"
	preset 1 webgl 1 "$WEBGL_ZIP" "$WEBGL_ZIP"
	preset 2 fallback 2 "$WEBGPU_ZIP" "$WEBGL_ZIP"
	# The start screen: the page prefetches the files of the renderer it will run before the player presses the button.
	preset 3 fallback_start 2 "$WEBGPU_ZIP" "$WEBGL_ZIP" true
} > "$P/export_presets.cfg"

run_editor() { # <log> <args...>
	local log="$1"
	shift
	XDG_DATA_HOME="$OUT/xdg/data" XDG_CONFIG_HOME="$OUT/xdg/config" XDG_CACHE_HOME="$OUT/xdg/cache" \
		timeout 600 xvfb-run -a -s "-screen 0 1280x720x24" "$GODOT" --audio-driver Dummy --path "$P" "$@" > "$log" 2>&1
}

run_editor "$OUT/import.log" --import --headless || true
status=0
for mode in webgpu webgl fallback fallback_start; do
	mkdir -p "$OUT/$mode"
	run_editor "$OUT/export_$mode.log" --verbose --export-release "$mode" "$OUT/$mode/index.html"
	rc=$?
	if [[ ! -f "$OUT/$mode/index.html" ]]; then
		echo "FAIL $mode: no index.html (editor exit $rc, log $OUT/export_$mode.log)"
		status=1
		continue
	fi
	echo "exported $mode (editor exit $rc):"
	(cd "$OUT/$mode" && ls -l --block-size=K | sed 1d | awk '{printf "    %8s  %s\n", $5, $9}')
done
exit $status
