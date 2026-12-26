#!/usr/bin/env bash
# What WebGL 2 refuses, or a weak device lacks, on the Compatibility renderer (task 906): 2D shadows without linear float
# filtering, HDR 2D without float colour buffers, a particle heightfield, the user's 32-bit float textures with linear filtering (1010), a mesh with normals and no tangents, and materials
# with many textures on 16 texture units, which keep every feature that fits (task 1009). Exports ./project from a WebGL 2 template and loads it in real-GPU Chrome (~4 min).
#   webgpu_tests/gl_limits/run.sh <webgl template zip> <work dir> [editor binary] [--only <restriction>]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
TEMPLATE="${1:?template zip}"; W="${2:?work dir}"; shift 2
EDITOR=""
[[ $# -gt 0 && "$1" != --* ]] && { EDITOR="$1"; shift; }
[[ -n "$EDITOR" ]] || EDITOR="$HERE/../../bin/godot.linuxbsd.editor.x86_64"
mkdir -p "$W"
W="$(realpath "$W")"
PROJECT_DIR="$HERE/project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/export" "$EDITOR" | tail -1 || exit 1
rc=0
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/export/site" --shots "$W/logs" "$@" || rc=1
# The canvas prototype that reads its instance data from a texture (task 945) takes one more unit: the 2D cases again with it.
rm -rf "$W/instex-project"
cp -r "$HERE/project" "$W/instex-project"
sed -i 's|^\[rendering\]|[rendering]\ngl_compatibility/prototype_canvas_instance_texture=true|' "$W/instex-project/project.godot"
PROJECT_DIR="$W/instex-project" "$HERE/../gl_perf/export.sh" "$TEMPLATE" "$W/instex" "$EDITOR" | tail -1 || exit 1
echo "=== canvas instance data from a texture"
xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/run.mjs" --dir "$W/instex/site" --shots "$W/logs-instex" --canvas-only 1 "$@" || rc=1
exit $rc
