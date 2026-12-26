#!/usr/bin/env bash
# A Forward Mobile web export is baked: the page converts no shader to WGSL at run time (board task 999).
#
#   webgpu_tests/web_mobile_bake/run.sh
#
# Exports a small Mobile 3D project (lit box, shadow, glow, a label), loads it in real-GPU Chrome under Xvfb and requires
# the page to run Forward Mobile with godotWebGPUShaderStats.translated == 0. An export whose baker cannot convert still
# draws, but converts every shader while the player waits, which multiplies the time to the first frame. So a command line
# export from an editor without wgsl_convert_cli beside it must fail and say so (task 1001); that is checked first.
# Playwright is the forward_plus tier's (npm install in ../forward_plus).
# Environment: EDITOR_BIN, TEMPLATE (a WebGPU nothreads web template whose shader toolchain id is the editor's; default this
# tree's bin/godot.web.template_release.wasm32.nothreads.zip), KEEP=1 keeps the scratch folder, MUTATE=1 makes the
# browser half export with the copy of the editor that has no wgsl_convert_cli, with shader_baker/allow_unbaked on (the
# check must then fail). Takes about 1 minute.
# Exit: 0 pass, 1 fail, 2 skip (no xvfb-run).
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.zip}"
command -v xvfb-run > /dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
[[ -x "$EDITOR" ]] || { echo "FAIL -- no editor at $EDITOR"; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "FAIL -- no web template at $TEMPLATE"; exit 1; }

WORK="$(mktemp -d)"
if [[ "${KEEP:-0}" == 1 ]]; then echo "scratch: $WORK"; else trap 'rm -rf "$WORK"' EXIT; fi
cp -r "$HERE/godot" "$WORK/project"
mkdir -p "$WORK/export" "$WORK/nocli"
cp "$EDITOR" "$WORK/nocli/editor"
ALLOW_UNBAKED=false
cat > "$WORK/project/export_presets.cfg" << PRESET
[preset.0]

name="WebGPU"
platform="Web"
runnable=true
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path="$WORK/export/index.html"
script_export_mode=1

[preset.0.options]

custom_template/debug=""
custom_template/release="$TEMPLATE"
variant/extensions_support=false
variant/thread_support=false
html/export_icon=false
shader_baker/allow_unbaked=$ALLOW_UNBAKED
PRESET

"$EDITOR" --headless --path "$WORK/project" --import > /dev/null 2>&1 || true
# No converter beside the editor: a command line export fails, names the tool and writes no page.
timeout 900 "$WORK/nocli/editor" --headless --path "$WORK/project" --export-release "WebGPU" "$WORK/export/index.html" \
	> "$WORK/nocli.log" 2>&1
CODE=$?
if [[ $CODE == 0 || $CODE == 124 || -f "$WORK/export/index.html" ]] || ! grep -q 'wgsl_convert_cli' "$WORK/nocli.log"; then
	echo "FAIL -- an export without wgsl_convert_cli must fail and name it (exit $CODE, log: KEEP=1 $0)"
	tail -5 "$WORK/nocli.log"
	exit 1
fi
echo "PASS -- an export without wgsl_convert_cli fails (exit $CODE)"
if [[ "${MUTATE:-0}" == 1 ]]; then
	EDITOR="$WORK/nocli/editor"
	sed -i 's/^shader_baker\/allow_unbaked=false/shader_baker\/allow_unbaked=true/' "$WORK/project/export_presets.cfg"
fi
# The bake needs a rendering device, and the editor must run the project's renderer: --rendering-driver alone makes it
# Forward+, which bakes Forward+'s shaders.
timeout 900 xvfb-run -a -s "-screen 0 1600x900x24" "$EDITOR" --rendering-method mobile --rendering-driver vulkan \
	--path "$WORK/project" --export-release "WebGPU" "$WORK/export/index.html" > "$WORK/editor.log" 2>&1
[[ -f "$WORK/export/index.shaders.pck" ]] || { echo "FAIL -- the export wrote no shader pack (log: KEEP=1 $0)"; tail -5 "$WORK/editor.log"; exit 1; }

xvfb-run -a -s "-screen 0 1600x900x24" node "$HERE/run.mjs" "$WORK/export" "$WORK/result.json" || { echo "FAIL -- the browser run failed"; exit 1; }
python3 -I - "$WORK/result.json" << 'PY'
import json, sys
r = json.load(open(sys.argv[1]))
s = r["stats"] or {}
bad = []
if r["done"] != "webgpu mobile":
    bad.append("wanted a finished run on 'webgpu mobile', got %r" % r["done"])
if s.get("translated") != 0 or not s.get("baked", 0) > 0:
    bad.append("shaders: baked=%s translated=%s (want baked > 0, translated == 0): %s" % (s.get("baked"), s.get("translated"), str(s.get("translatedNames", s.get("names")))[:300]))
if r["errs"]:
    bad.append("console errors: %s" % r["errs"][:3])
for b in bad:
    print("FAIL -- " + b)
if not bad:
    print("PASS -- Forward Mobile, baked=%s translated=0" % s.get("baked"))
sys.exit(1 if bad else 0)
PY
