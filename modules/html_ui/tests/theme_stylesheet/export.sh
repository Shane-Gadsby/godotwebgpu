#!/usr/bin/env bash
# Theme linked to a style sheet in a Web export (modules/html_ui/DESIGN.md "Theme from a style sheet"): exports examples/theme_stylesheet
# with the editor and the nothreads WebGPU template in bin/ (never installed anywhere), checks the style sheet went into the pack as a
# dependency of theme.tres, then runs the export in real-GPU Chrome on Xvfb and checks the page logs the linked theme and draws what
# the sheet says (pixels at the buttons and the panel against the sheet's colours).
# With RUNVAR=1 the page also moves the runtime variable --surface-hi (Theme.set_stylesheet_variable_override, task 326's incremental
# re-resolve) for 120 frames, prints the frame times (RUNVAR lines) and the check expects the plain button to end on the last value.
#   ./export.sh [--keep <dir>]     WEBGPU_REAL_GPU=1 is implied. EDITOR_BIN overrides the editor.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../../../webgpu_tests/lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="$ROOT/bin/godot.web.template_release.wasm32.nothreads.zip"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "missing $TEMPLATE (scons platform=web target=template_release dlink_enabled=no webgpu=yes opengl3=no threads=no)" >&2; exit 1; }
KEEP=""
[[ "${1:-}" == "--keep" ]] && KEEP="$2"
WORK="$(mktemp -d)"
trap '[[ -z "$KEEP" ]] && rm -rf "$WORK"' EXIT
cp -r "$ROOT/modules/html_ui/examples/theme_stylesheet" "$WORK/project"
if [[ -n "${RUNVAR:-}" ]]; then
	cat "$HERE/runvar_addendum.gd" >> "$WORK/project/main.gd"
fi
cat > "$WORK/project/export_presets.cfg" <<CFG
[preset.0]

name="Web"
platform="Web"
runnable=true
dedicated_server=false
custom_features=""
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path=""
patches=PackedStringArray()
encryption_include_filters=""
encryption_exclude_filters=""
encrypt_pck=false
encrypt_directory=false
script_export_mode=2

[preset.0.options]

shader_baker/allow_unbaked=true
custom_template/debug="$TEMPLATE"
custom_template/release="$TEMPLATE"
variant/extensions_support=false
variant/thread_support=false
vram_texture_compression/for_desktop=true
vram_texture_compression/for_mobile=false
html/export_icon=true
html/canvas_resize_policy=2
progressive_web_app/enabled=false
CFG
"$EDITOR" --headless --path "$WORK/project" --import >/dev/null 2>&1 || true
mkdir -p "$WORK/out"
"$EDITOR" --headless --path "$WORK/project" --export-release "Web" "$WORK/out/index.html" 2>&1 | grep -E "ERROR|error|WARNING: .*theme" | head -5
[[ -f "$WORK/out/index.pck" ]] || { echo "FAIL export produced no index.pck" >&2; exit 1; }
# The style sheet, the page and the theme are in the pack.
for f in res://style.css res://theme.tres res://page.html; do
	if grep -aq "$f" "$WORK/out/index.pck"; then echo "PASS pack has $f"; else echo "FAIL pack lacks $f"; exit 1; fi
done
echo "pack: $(stat -c %s "$WORK/out/index.pck") bytes"
cd "$HERE"
EXPORT_DIR="$WORK/out" WEBGPU_REAL_GPU=1 xvfb-run -a -s "-screen 0 1280x800x24" node export_check.mjs "$WORK/out" ${SHOT:+--shot "$SHOT"}
rc=$?
[[ -n "$KEEP" ]] && cp -r "$WORK/out" "$KEEP"
exit $rc
