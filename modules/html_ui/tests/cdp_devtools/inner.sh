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
if [[ "$PART" == link_test ]]; then
	# DevTools on a RELEASE export (board task 655, the release half): the project exported with the native release template, which has no remote
	# debugger, so the game connects out to the editor's device link (editor setting network/html_ui_devtools/device_link_enable, which the plugin
	# turns on for this part). Four exports: `link` (export option html_ui/devtools/enable_in_release, the address of this editor's link), `off`
	# (the option off: it must open no socket), `fake` (the address of a stand-in editor of the test, which proves the game refuses an editor that
	# does not hold the token) and `rogue` (exported from a copy of the project that this editor has never seen, so its token is unknown here).
	# TEMPLATE_RELEASE_BIN overrides the template.
	ROOT="$(cd "$HERE/../../../.." && pwd)"
	TEMPLATE="${TEMPLATE_RELEASE_BIN:-$ROOT/bin/godot.linuxbsd.template_release.x86_64}"
	if [[ ! -x "$TEMPLATE" ]]; then echo "[CDP-TEST] SKIP no release template at $TEMPLATE"; exit 0; fi
	command -v strace >/dev/null || { echo "[CDP-TEST] SKIP strace is not installed"; exit 0; }
	# A message only the game's half of the link holds: the scons option is off by default.
	grep -aF "too many wrong proofs, so this game stops" "$TEMPLATE" >/dev/null || { echo "[CDP-TEST] SKIP the release template was built without html_ui_release_devtools=yes: $TEMPLATE"; exit 0; }
	export LINK_OUT="$WORK/link"
	export LINK_FAKE_PORT=$((CDP_TEST_LINK_PORT + 1))
	mkdir -p "$LINK_OUT"
	sed -i 's|^config/name=|run/main_scene="res://game.tscn"\nconfig/name=|' "$WORK/project/project.godot"
	cp -r "$WORK/project" "$WORK/rogue_project"
	export_release() { # project, name, option, address
		cat > "$1/export_presets.cfg" <<PRESET
[preset.0]

name="Linux"
platform="Linux"
runnable=true
export_filter="all_resources"
include_filter="*.html,*.css,*.woff2"
export_path=""
script_export_mode=2

[preset.0.options]

html_ui/devtools/enable=false
html_ui/devtools/enable_in_release=$3
html_ui/devtools/release_editor_address="$4"
binary_format/embed_pck=false
binary_format/architecture="x86_64"
custom_template/release="$TEMPLATE"
PRESET
		"$EDITOR" --headless --path "$1" --export-release Linux "$LINK_OUT/$2.x86_64" > "$WORK/export_$2.log" 2>&1
		rm -f "$1/export_presets.cfg"
	}
	export_release "$WORK/rogue_project" rogue true "127.0.0.1:$CDP_TEST_LINK_PORT"
	export_release "$WORK/project" link true "127.0.0.1:$CDP_TEST_LINK_PORT"
	export_release "$WORK/project" off false "127.0.0.1:$CDP_TEST_LINK_PORT"
	export_release "$WORK/project" fake true "127.0.0.1:$LINK_FAKE_PORT"
fi
if [[ "$PART" == web_link_test ]]; then
	# DevTools on a RELEASE export for the web (board task 655): the same project exported with the web release template (nothreads, dlink), once
	# with html_ui/devtools/enable_in_release and once without, served from a static server and run in headed Chrome on the real GPU (this part's
	# display is the Xvfb of run.sh). The page connects to the editor's device link with the browser's own WebSocket. WEB_TEMPLATE_ZIP overrides the template.
	ROOT="$(cd "$HERE/../../../.." && pwd)"
	ZIP="${WEB_TEMPLATE_ZIP:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.dlink.zip}"
	if [[ ! -f "$ZIP" ]]; then echo "[CDP-TEST] SKIP no web release template at $ZIP"; exit 0; fi
	[[ -x /usr/bin/google-chrome-stable || -n "${CHROME_BIN:-}" ]] || { echo "[CDP-TEST] SKIP no system Chrome"; exit 0; }
	export WEB_OUT="$WORK/web"
	unzip -p "$ZIP" '*.wasm' | grep -aF "too many wrong proofs, so this game stops" >/dev/null || { echo "[CDP-TEST] SKIP the web release template was built without html_ui_release_devtools=yes: $ZIP"; exit 0; }
	mkdir -p "$WEB_OUT/on" "$WEB_OUT/off"
	sed -i 's|^config/name=|run/main_scene="res://game.tscn"\nconfig/name=|' "$WORK/project/project.godot"
	for OPT in true false; do
		NAME=$([[ $OPT == true ]] && echo on || echo off)
		cat > "$WORK/project/export_presets.cfg" <<PRESET
[preset.0]

name="Web"
platform="Web"
runnable=true
dedicated_server=false
custom_features=""
export_filter="all_resources"
include_filter="*.html,*.css,*.woff2"
exclude_filter=""
export_path=""
script_export_mode=2

[preset.0.options]

shader_baker/allow_unbaked=true
custom_template/release="$ZIP"
variant/extensions_support=true
variant/thread_support=false
vram_texture_compression/for_desktop=true
vram_texture_compression/for_mobile=false
html/export_icon=true
html/canvas_resize_policy=1
html/focus_canvas_on_start=true
progressive_web_app/enabled=false
html_ui/devtools/enable=false
html_ui/devtools/enable_in_release=$OPT
html_ui/devtools/release_editor_address="127.0.0.1:$CDP_TEST_LINK_PORT"
PRESET
		"$EDITOR" --headless --path "$WORK/project" --export-release Web "$WEB_OUT/$NAME/index.html" > "$WORK/export_web_$NAME.log" 2>&1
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
