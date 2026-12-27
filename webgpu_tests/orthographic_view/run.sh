#!/usr/bin/env bash
# Orthographic cameras shade along their own axis (check.gd, task 1112), on Forward+, Mobile and Compatibility, offscreen.
#
#   ./run.sh [editor] [picture folder]
#
# The Vulkan methods run on lavapipe unless VK_ICD_FILENAMES says otherwise, so they need no GPU and no lock.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$HERE/../lib/silent.sh"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}}"
OUT="${2:-}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR (build it first)"; exit 1; }
export VK_ICD_FILENAMES="${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}"
status=0
for method in forward_plus mobile gl_compatibility; do
    driver=vulkan
    [[ "$method" == gl_compatibility ]] && driver=opengl3
    args=()
    if [[ -n "$OUT" ]]; then
        mkdir -p "$OUT/$method"
        args=(-- --out "$(cd "$OUT/$method" && pwd)")
    fi
    lines="$(env -u WAYLAND_DISPLAY xvfb-run -a -s "-screen 0 1280x720x24" timeout 600 "$EDITOR" --path "$HERE" \
        --rendering-driver "$driver" --rendering-method "$method" -s check.gd "${args[@]}" 2>&1 |
        grep -E "^(adapter|PASS|FAIL|DONE|SCRIPT ERROR|SHADER ERROR|ERROR)" || true)"
    echo "$lines"
    grep -q "DONE failures=0" <<< "$lines" || status=1
done
rm -rf "$HERE/.godot"
exit $status
