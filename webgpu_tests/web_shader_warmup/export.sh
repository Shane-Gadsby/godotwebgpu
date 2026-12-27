#!/usr/bin/env bash
# Exports the "Compile shaders while loading" fixture (make_project.py) as WebGL 2 games, from this tree's editor and WebGL
# release template, never from an installed editor or template folder (board task 382):
#   <out>/off         option off (the engine of this tree)
#   <out>/on          option on: the project's scenes are recorded while exporting
#   <out>/on_extra    option on, and the list of a played run (--gl-shader-record) added, for what only code shows
#   <out>/default     the option not named in the preset: what a new preset gets, which is off (board task 854)
#   <out>/base        option off, with BASE_TEMPLATE (a WebGL template of the commit before the option), when given
# Usage: OUT=<out dir> [BASE_TEMPLATE=<zip>] export.sh [editor binary]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
: "${OUT:?set OUT to the folder the exports go in}"
mkdir -p "$OUT"
OUT="$(cd "$OUT" && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WEBGL_ZIP="${WEBGL_TEMPLATE:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.webgl.zip}"
for f in "$GODOT" "$WEBGL_ZIP"; do
	[[ -e "$f" ]] || { echo "export.sh: $f not found (build it first)"; exit 1; }
done
source "$HERE/../lib/silent.sh"

P="$OUT/project"
rm -rf "$P" "$OUT/off" "$OUT/on" "$OUT/on_extra" "$OUT/default" "$OUT/base" "$OUT/xdg"
mkdir -p "$P" "$OUT/xdg/data" "$OUT/xdg/config" "$OUT/xdg/cache"
python3 -I "$HERE/make_project.py" "$P" || exit 1

run_editor() { # <log> <args...>
	local log="$1"
	shift
	XDG_DATA_HOME="$OUT/xdg/data" XDG_CONFIG_HOME="$OUT/xdg/config" XDG_CACHE_HOME="$OUT/xdg/cache" \
		timeout 900 xvfb-run -a -s "-screen 0 1280x720x24" "$GODOT" --audio-driver Dummy "$@" > "$log" 2>&1
}

run_editor "$OUT/import.log" --headless --path "$P" --import || true

# A played run of the game records what no scene file shows (the environment change of its last stage).
run_editor "$OUT/record_run.log" --path "$P" --rendering-method gl_compatibility --rendering-driver opengl3 --gl-shader-record "$OUT/run.glshaders"
[[ -f "$OUT/run.glshaders" ]] || { echo "FAIL: the played run recorded no list (see $OUT/record_run.log)"; exit 1; }

preset() { # <index> <name> <template> <compile while loading> <extra list>
	printf '[preset.%s]\nname="%s"\nplatform="Web"\nrunnable=true\nexport_filter="all_resources"\nexport_path=""\ninclude_filter=""\nexclude_filter=""\n\n' "$1" "$2"
	printf '[preset.%s.options]\n' "$1"
	printf 'custom_template/debug="%s"\ncustom_template/release="%s"\n' "$3" "$3"
	printf 'custom_template/webgl_debug="%s"\ncustom_template/webgl_release="%s"\n' "$3" "$3"
	printf 'variant/renderer=1\nvariant/extensions_support=false\nvariant/thread_support=false\nhtml/export_icon=false\n'
	printf 'vram_texture_compression/for_desktop=true\nvram_texture_compression/for_mobile=true\n'
	if [[ -n "$4" ]]; then printf 'shader_warmup/compile_shaders_while_loading=%s\n' "$4"; fi
	printf 'shader_warmup/record_scenes=true\n'
	if [[ -n "${5:-}" ]]; then printf 'shader_warmup/extra_lists=["%s"]\n' "$5"; fi
	printf '\n'
}
{
	preset 0 off "$WEBGL_ZIP" false
	preset 1 on "$WEBGL_ZIP" true
	preset 2 on_extra "$WEBGL_ZIP" true "$OUT/run.glshaders"
	preset 3 default "$WEBGL_ZIP" ""
	if [[ -n "${BASE_TEMPLATE:-}" ]]; then preset 4 base "$BASE_TEMPLATE" false; fi
} > "$P/export_presets.cfg"

status=0
for mode in off on on_extra default $([[ -n "${BASE_TEMPLATE:-}" ]] && echo base); do
	mkdir -p "$OUT/$mode"
	run_editor "$OUT/export_$mode.log" --headless --path "$P" --export-release "$mode" "$OUT/$mode/index.html"
	rc=$?
	if [[ ! -f "$OUT/$mode/index.html" ]]; then
		echo "FAIL $mode: no index.html (editor exit $rc, log $OUT/export_$mode.log)"
		status=1
		continue
	fi
	echo "exported $mode (editor exit $rc):"
	(cd "$OUT/$mode" && ls -l --block-size=K | sed 1d | awk '{printf "    %8s  %s\n", $5, $9}')
	grep -h "Compile Shaders While Loading\|shader programs" "$OUT/export_$mode.log" | head -5
done
exit $status
