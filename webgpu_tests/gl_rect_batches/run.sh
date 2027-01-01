#!/usr/bin/env bash
# 2D rect batches on WebGL 2 (task 900): a batch sets its 8 instance attribute pointers and draws, without unbinding the
# vertex array, and the picture is the same whether neighbouring rects share a batch or not. Then the native editor counts
# the binds of the normal, specular and emission maps across materials (task 945; on the web the GL state shadow hides them). Exports ./project from a
# WebGL 2 template and loads it in real-GPU Chrome on a hidden display (~1 min). Fails on a template from before task 900.
# Task 916: rects of different textures share a batch (fails before it), with the pictures of `max_batch_textures=1`.
#   webgpu_tests/gl_rect_batches/run.sh <webgl template zip> <work dir> [editor binary] [--counts-only]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
# The same project with every batch ending at a change of texture (task 916), for the pictures to compare with.
rm -rf "$W/apart_project" && mkdir -p "$W" && cp -r "$HERE/project" "$W/apart_project"
sed -i 's|^\[rendering\]|[rendering]\ngl_compatibility/max_batch_textures=1|' "$W/apart_project/project.godot"
grep -q '^gl_compatibility/max_batch_textures=1' "$W/apart_project/project.godot" || { echo "FAIL no [rendering] section"; exit 1; }
PROJECT_DIR="$W/apart_project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export_apart" "$EDITOR" | tail -1 || exit 1
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site" --apart "$W/export_apart/site" --out "$W" "$@" || exit 1

# 1000 sprites, 4 materials in turn, one sprite in 7 with maps of its own: 573 binds, 3000 before task 945.
rm -rf "$W/native" && mkdir -p "$W/native" && cp -r "$HERE/project" "$W/native/project"
export XDG_DATA_HOME="$W/native/data" XDG_CONFIG_HOME="$W/native/config" XDG_CACHE_HOME="$W/native/cache" PULSE_SINK=claude_silent
"$EDITOR" --headless --path "$W/native/project" --import >"$W/native/import.log" 2>&1
BINDS=$(timeout 200 xvfb-run -a -s "-screen 0 1280x720x24" "$EDITOR" --verbose --path "$W/native/project" --rendering-driver opengl3 \
	-- mats=1000 shot="$W/native/mats.png" 2>&1 | grep -o 'map_binds=[0-9]*' | tail -1 | cut -d= -f2)
if [[ -n "$BINDS" && "$BINDS" -lt 700 ]]; then
	echo "ok   native: $BINDS map binds for 1000 sprites of 4 materials"
else
	echo "FAIL native: '${BINDS}' map binds for 1000 sprites of 4 materials (under 700)"
	exit 1
fi
