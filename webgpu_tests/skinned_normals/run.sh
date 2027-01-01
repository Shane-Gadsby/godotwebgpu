#!/usr/bin/env bash
# ARRAY_FLAG_RECOMPUTE_SKINNED_NORMALS rendered by Forward+, Mobile and Compatibility (check.gd), offscreen; with
# WEB_TEMPLATE also by a WebGL 2 export (web.mjs).
#
#   ./run.sh [editor]
#   WEB_TEMPLATE=<webgl web template zip> [PLAYWRIGHT_DIR=<dir>] ./run.sh [editor] [work dir]
#
# On lavapipe and llvmpipe unless VK_ICD_FILENAMES or LIBGL_ALWAYS_SOFTWARE say otherwise, so the native runs need no
# GPU and no lock. The web run is headed system Chrome on the card: `pb lock gpu` first.
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR (build it first)"; exit 1; }
export VK_ICD_FILENAMES="${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}"
export LIBGL_ALWAYS_SOFTWARE="${LIBGL_ALWAYS_SOFTWARE:-1}"
status=0
for method in forward_plus mobile gl_compatibility; do
    driver=vulkan
    [[ "$method" == gl_compatibility ]] && driver=opengl3
    xvfb-run -a -s "-screen 0 1920x1080x24" "$EDITOR" --path "$HERE" --rendering-driver "$driver" --rendering-method "$method" -s check.gd 2>&1 |
        grep -E "^(adapter|PASS|FAIL|DONE|SCRIPT ERROR|SHADER ERROR|ERROR)" | tee /dev/stderr | grep -q "DONE failures=0" || status=1
done
if [[ -n "${WEB_TEMPLATE:-}" ]]; then
    WORK="${2:-$(mktemp -d)}"
    rm -rf "$WORK/project" && mkdir -p "$WORK/project"
    cp "$HERE/check.gd" "$HERE/project.godot" "$WORK/project/"
    # An export has no -s: the same script is the main loop, beside an empty main scene.
    printf 'class_name SkinnedNormalsWeb\nextends "res://check.gd"\n' >"$WORK/project/web_main.gd"
    printf '[gd_scene format=3]\n\n[node name="Main" type="Node"]\n' >"$WORK/project/main.tscn"
    sed -i 's|^\[application\]|[application]\nrun/main_loop_type="SkinnedNormalsWeb"\nrun/main_scene="res://main.tscn"|' "$WORK/project/project.godot"
    printf '\n[rendering]\nrenderer/rendering_method.web="gl_compatibility"\n' >>"$WORK/project/project.godot"
    PROJECT_DIR="$WORK/project" RESIZE_POLICY=2 "$HERE/../gl_perf/export.sh" "$WEB_TEMPLATE" "$WORK/export" "$EDITOR" | tail -1 || exit 1
    xvfb-run -a -s "-screen 0 1280x720x24" node "$HERE/web.mjs" --dir "$WORK/export/site" || status=1
fi
exit $status
