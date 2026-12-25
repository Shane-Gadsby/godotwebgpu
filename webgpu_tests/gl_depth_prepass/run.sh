#!/usr/bin/env bash
# The Compatibility renderer's depth pre-pass on the web (task 843): project/ is exported and drawn in Chrome. Plain
# opaque surfaces are drawn with one shared depth material, near ones first; the pre-pass is left out on tile-based GPUs,
# read from the unmasked renderer name, unless something needs its depth; and every picture is the same with and without
# it. Needs the card, Chrome and a WebGL 2 web template.
# Usage: webgpu_tests/gl_depth_prepass/run.sh [editor binary] [template zip]. PREPASS_OUT=<dir> keeps the pictures. ~1 min.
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
[[ -n "${PREPASS_OUT:-}" ]] && mkdir -p "$PREPASS_OUT"
# Chrome keeps its own XDG folders.
unset XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME
HARNESS_HIDDEN_DISPLAY=1 PULSE_SINK=claude_silent xvfb-run -a -s "-screen 0 1280x720x24" \
	node "$HERE/run.mjs" --dir "$WORK/site" ${PREPASS_OUT:+--out "$PREPASS_OUT"}
