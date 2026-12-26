#!/usr/bin/env bash
# Compatibility renderer, task 866: shadow textures are given back when nothing uses them, and a slot can hold an omni light's cube
# or a spot light's map. Exports the fixture with a WebGL 2 template and counts the shadow textures alive in Chrome, comparing
# pictures taken before and after. About two minutes.
# Usage: run.sh [template zip] [editor binary]
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
ZIP="$(realpath "${1:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.webgl.zip}")"
GODOT="${2:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
OUT="${OUT:-$(mktemp -d)}"
mkdir -p "$OUT/xdg/data" "$OUT/xdg/config" "$OUT/xdg/cache" "$OUT/web" "$OUT/project"
OUT="$(cd "$OUT" && pwd)"
cp "$HERE"/project/* "$OUT/project/"
{
	printf '[preset.0]\nname="web"\nplatform="Web"\nrunnable=true\nexport_filter="all_resources"\nexport_path=""\ninclude_filter=""\nexclude_filter=""\n\n'
	printf '[preset.0.options]\ncustom_template/debug="%s"\ncustom_template/release="%s"\n' "$ZIP" "$ZIP"
	printf 'custom_template/webgl_debug="%s"\ncustom_template/webgl_release="%s"\n' "$ZIP" "$ZIP"
	printf 'variant/renderer=1\nvariant/extensions_support=false\nvariant/thread_support=false\nhtml/export_icon=false\n'
} >"$OUT/project/export_presets.cfg"
for step in "--import" "--export-release web $OUT/web/index.html"; do
	# shellcheck disable=SC2086
	XDG_DATA_HOME="$OUT/xdg/data" XDG_CONFIG_HOME="$OUT/xdg/config" XDG_CACHE_HOME="$OUT/xdg/cache" \
		timeout 600 "$GODOT" --headless --path "$OUT/project" $step >>"$OUT/export.log" 2>&1 || true
done
[ -f "$OUT/web/index.html" ] || { echo "FAIL: no export, see $OUT/export.log"; exit 1; }
xvfb-run -a -s "-screen 0 1920x1080x24" node "$HERE/run.mjs" "$OUT/web"
