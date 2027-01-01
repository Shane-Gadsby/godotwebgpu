#!/usr/bin/env bash
# The 2D GI passes on the web (board task 545): exports project/ with this tree's editor and nothreads web template, runs the fixture
# in headed real-GPU Chrome under Xvfb (WebGPU Forward+), and checks that (1) the formulas of check.py hold there (check.py --web),
# and (2) every probe it read agrees with the native Forward+ run of the same fixture (the shaders are the same SPIR-V through the
# WGSL converter, so a mean difference above 3 % means a pass differs). The native result comes from this tree's editor in the same
# call, or from NATIVE_RESULT=<result.json>.
# WEBGL=1 runs it on the Compatibility renderer (WebGL 2) instead, from a template built with opengl3=yes (TEMPLATE_ZIP), against
# the native Compatibility run.
# EDITOR_BIN and TEMPLATE_ZIP override the editor and the template (built from the same tree, the export is baked); OUT names the
# scratch folder (about 2 minutes). Hold the gpu lock around the Chrome part (EXPORT_ONLY=1 stops after the export).
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE_ZIP:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.zip}"
OUT="${OUT:-$(mktemp -d)}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "no template at $TEMPLATE" >&2; exit 1; }
rm -rf "$OUT/export" "$OUT/web" "$OUT/project" && mkdir -p "$OUT/export" "$OUT/config" "$OUT/data" "$OUT/cache"
cp -r "$HERE/project" "$OUT/project"
method=forward_plus
label="WebGPU"
if [[ -n "${WEBGL:-}" ]]; then
	method=compatibility
	label="WebGL 2"
	printf '\n[rendering]\n\nrenderer/rendering_method.web="gl_compatibility"\n' >>"$OUT/project/project.godot"
fi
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
$( [[ -z "${WEBGL:-}" ]] || printf 'custom_template/webgl_debug="%s"\ncustom_template/webgl_release="%s"\nvariant/renderer=1' "$TEMPLATE" "$TEMPLATE" )
variant/extensions_support=false
variant/thread_support=false
vram_texture_compression/for_desktop=true
vram_texture_compression/for_mobile=false
html/export_icon=false
html/canvas_resize_policy=1
PRESET
export XDG_CONFIG_HOME="$OUT/config" XDG_DATA_HOME="$OUT/data" XDG_CACHE_HOME="$OUT/cache"
"$EDITOR" --headless --path "$OUT/project" --import >/dev/null 2>&1 || true
xvfb-run -a -s "-screen 0 1280x720x24" "$EDITOR" --rendering-driver vulkan --path "$OUT/project" --export-release "Web" "$OUT/export/index.html" >"$OUT/export.log" 2>&1
[[ -f "$OUT/export/index.html" ]] || { echo "export produced no index.html (see $OUT/export.log)" >&2; exit 1; }
echo "export in $OUT/export"
[[ -n "${EXPORT_ONLY:-}" ]] && exit 0

status=0
NATIVE="${NATIVE_RESULT:-$OUT/native/$method/result.json}"
if [[ -z "${NATIVE_RESULT:-}" ]]; then
	OUT="$OUT/native" RENDERERS=$method bash "$HERE/run.sh" "$EDITOR" > "$OUT/native.log" 2>&1 || { echo "FAIL the native run failed (see $OUT/native.log)"; status=1; }
fi
mkdir -p "$OUT/web"
(cd "$HERE" && EXPORT_DIR="$OUT/export" OUT_DIR="$OUT/web" xvfb-run -a -s "-screen 0 1280x720x24" node run_web.mjs) || { echo "FAIL the web run failed"; status=1; }
[[ -f "$OUT/web/result.json" ]] || { echo "FAIL no web result"; exit 1; }
echo "== web ($label, real GPU)"
python3 -I "$HERE/check.py" "$OUT/web/result.json" --web || status=1
if [[ -n "${MUTATE:-}" ]]; then
	for kind in falloff surface energy quarter leak gap fix_same fix_info capture_mode capture_bounce passes layout off_info off_pixels off_on empty c_formula c_physics c_strength c_zero c_off c_offhash c_mask1 c_mask3 c_wall c_tiles c_z c_normal c_normal_left l_none l_energy l_size l_sub l_off l_shadow o_wall o_line o_alpha0 o_mask0 o_light o_texel o_draws o_uploads o_stale; do
		python3 -I "$HERE/check.py" "$OUT/web/result.json" --web --mutate "$kind" | tail -1 || status=1
	done
fi
python3 -I "$HERE/parity.py" "$NATIVE" "$OUT/web/result.json" --what "web against native" || status=1
exit $status
