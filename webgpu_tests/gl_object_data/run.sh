#!/usr/bin/env bash
# The Compatibility renderer sends what a draw needs of its object in one uniform call (task 844): project/ is exported
# and drawn in Chrome with a mesh per instance and with shared meshes. The pictures must match and each draw must cost
# about one glUniform*() call. Needs the card, Chrome and a WebGL 2 web template.
# Usage: webgpu_tests/gl_object_data/run.sh [editor binary] [template zip]. OBJECT_DATA_OUT=<dir> keeps the pictures. ~40 s.
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${1:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="$(realpath -m "${2:-$HERE/../../bin/godot.web.template_release.wasm32.nothreads.webgl.zip}")"
[[ -x "$GODOT" ]] || { echo "run.sh: editor $GODOT not found"; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "run.sh: template $TEMPLATE not found"; exit 1; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp -r "$HERE/project" "$WORK/project"
mkdir -p "$WORK/site" "$WORK/config" "$WORK/data" "$WORK/cache"
sed -i "s|@TEMPLATE@|$TEMPLATE|" "$WORK/project/export_presets.cfg"
export XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" XDG_CACHE_HOME="$WORK/cache"
"$GODOT" --headless --path "$WORK/project" --import > "$WORK/import.log" 2>&1
"$GODOT" --headless --path "$WORK/project" --export-release web "$WORK/site/index.html" > "$WORK/export.log" 2>&1
[[ -f "$WORK/site/index.wasm" ]] || { echo "run.sh: export failed"; tail -20 "$WORK/export.log"; exit 1; }
[[ -n "${OBJECT_DATA_OUT:-}" ]] && mkdir -p "$OBJECT_DATA_OUT"
# Chrome keeps its own XDG folders.
unset XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME
HARNESS_HIDDEN_DISPLAY=1 PULSE_SINK=claude_silent xvfb-run -a -s "-screen 0 1280x720x24" \
	node "$HERE/run.mjs" --dir "$WORK/site" ${OBJECT_DATA_OUT:+--out "$OBJECT_DATA_OUT"}
