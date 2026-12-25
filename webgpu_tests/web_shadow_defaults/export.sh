#!/usr/bin/env bash
# Exports the fixture as a "WebGL 2 (Compatibility)" web game, once per variant:
#   <out>/defaults  no shadow settings: the engine's own
#   <out>/handset   the project's own values (1024 atlases, Soft High filter), which must be kept
#   <out>/webtag    the project's own ".web" overrides equal to the plain defaults, which must be kept
# Usage: OUT=<empty out dir> export.sh <WebGL 2 web_nothreads release template zip> [editor binary]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
: "${OUT:?set OUT to the folder the exports go in}"
ZIP="$(realpath "${1:?template zip}")"
GODOT="${2:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
mkdir -p "$OUT/xdg/data" "$OUT/xdg/config" "$OUT/xdg/cache"
OUT="$(cd "$OUT" && pwd)"

run_editor() { # <log> <project> <args...>
	local log="$1" project="$2"
	shift 2
	XDG_DATA_HOME="$OUT/xdg/data" XDG_CONFIG_HOME="$OUT/xdg/config" XDG_CACHE_HOME="$OUT/xdg/cache" \
		timeout 600 "$GODOT" --headless --path "$project" "$@" > "$log" 2>&1
}

status=0
for variant in defaults handset webtag; do
	P="$OUT/project_$variant"
	mkdir -p "$P" "$OUT/$variant"
	cp "$HERE"/project/* "$P/"
	case "$variant" in
		handset)
			cat >> "$P/project.godot" << 'CFG'
lights_and_shadows/directional_shadow/size=1024
lights_and_shadows/directional_shadow/soft_shadow_filter_quality=4
lights_and_shadows/positional_shadow/atlas_size=1024
lights_and_shadows/positional_shadow/soft_shadow_filter_quality=4
CFG
			;;
		webtag)
			cat >> "$P/project.godot" << 'CFG'
lights_and_shadows/directional_shadow/size.web=4096
lights_and_shadows/directional_shadow/soft_shadow_filter_quality.web=2
lights_and_shadows/positional_shadow/atlas_size.web=4096
lights_and_shadows/positional_shadow/soft_shadow_filter_quality.web=2
CFG
			;;
	esac
	{
		printf '[preset.0]\nname="web"\nplatform="Web"\nrunnable=true\nexport_filter="all_resources"\nexport_path=""\ninclude_filter=""\nexclude_filter=""\n\n'
		printf '[preset.0.options]\ncustom_template/debug="%s"\ncustom_template/release="%s"\n' "$ZIP" "$ZIP"
		printf 'custom_template/webgl_debug="%s"\ncustom_template/webgl_release="%s"\n' "$ZIP" "$ZIP"
		printf 'variant/renderer=1\nshader_warmup/compile_shaders_while_loading=false\nvariant/extensions_support=false\nvariant/thread_support=false\nhtml/export_icon=false\n'
	} > "$P/export_presets.cfg"
	run_editor "$OUT/import_$variant.log" "$P" --import || true
	run_editor "$OUT/export_$variant.log" "$P" --export-release web "$OUT/$variant/index.html"
	rc=$?
	if [[ ! -f "$OUT/$variant/index.html" ]]; then
		echo "FAIL $variant: no index.html (editor exit $rc, log $OUT/export_$variant.log)"
		status=1
	fi
done
exit $status
