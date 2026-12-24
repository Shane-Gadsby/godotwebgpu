#!/usr/bin/env bash
# Runs inside xvfb-run, one part of run.sh: the editor in the background, the Node client ($PART.mjs) against it, then the editor is told to quit.
# A part named *_headless_ runs the editor with --headless (no window, the dummy renderer): what draws nothing must say so.
if [[ "$PART" == device_test ]]; then
	# DevTools on a device (board task 655): two debug exports of the project made by this editor binary, one with the export option
	# html_ui/devtools/enable and one without, from the very project the editor then opens (the editor keeps the token of the first in its
	# project metadata), run from the debug template as the stand-in for a phone. TEMPLATE_BIN overrides the template.
	ROOT="$(cd "$HERE/../../../.." && pwd)"
	TEMPLATE="${TEMPLATE_BIN:-$ROOT/bin/godot.linuxbsd.template_debug.x86_64}"
	if [[ ! -x "$TEMPLATE" ]]; then echo "[CDP-TEST] SKIP no debug template at $TEMPLATE"; exit 0; fi
	export DEVICE_OUT="$WORK/device"
	mkdir -p "$DEVICE_OUT"
	sed -i 's|^config/name=|run/main_scene="res://game.tscn"\nconfig/name=|' "$WORK/project/project.godot"
	for OPT in true false; do
		cat > "$WORK/project/export_presets.cfg" <<PRESET
[preset.0]

name="Linux"
platform="Linux"
runnable=true
export_filter="all_resources"
include_filter="*.html,*.css,*.woff2"
export_path=""
script_export_mode=2

[preset.0.options]

html_ui/devtools/enable=$OPT
binary_format/embed_pck=false
binary_format/architecture="x86_64"
custom_template/debug="$TEMPLATE"
PRESET
		NAME=$([[ $OPT == true ]] && echo device || echo off)
		"$EDITOR" --headless --path "$WORK/project" --export-debug Linux "$DEVICE_OUT/$NAME.x86_64" > "$WORK/export_$NAME.log" 2>&1
	done
	rm -f "$WORK/project/export_presets.cfg"
fi
if [[ "$PART" == *_headless_* ]]; then
	"$EDITOR" --editor --headless --path "$WORK/project" > "$WORK/editor.log" 2>&1 &
else
	"$EDITOR" --editor --path "$WORK/project" --resolution 1600x1000 --position 0,0 --rendering-driver opengl3 > "$WORK/editor.log" 2>&1 &
fi
EP=$!
for i in $(seq 1 90); do [[ -f "$CDP_TEST_DIR/ready.json" ]] && break; kill -0 $EP 2>/dev/null || break; sleep 1; done
if [[ ! -f "$CDP_TEST_DIR/ready.json" ]]; then
	echo "[CDP-TEST] FAIL the editor never got ready"; tail -20 "$WORK/editor.log"; kill $EP 2>/dev/null; exit 98
fi
node "$HERE/$PART.mjs" "$CDP_TEST_DIR"
CODE=$?
for i in $(seq 1 20); do kill -0 $EP 2>/dev/null || break; sleep 1; done
kill $EP 2>/dev/null
exit $CODE
