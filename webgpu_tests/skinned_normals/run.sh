#!/usr/bin/env bash
# ARRAY_FLAG_RECOMPUTE_SKINNED_NORMALS rendered by Forward+ and Mobile (check.gd), offscreen.
#
#   ./run.sh [editor]
#
# On lavapipe unless VK_ICD_FILENAMES says otherwise, so it needs no GPU and no lock.
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR (build it first)"; exit 1; }
export VK_ICD_FILENAMES="${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}"
status=0
for method in forward_plus mobile; do
    xvfb-run -a -s "-screen 0 1920x1080x24" "$EDITOR" --path "$HERE" --rendering-driver vulkan --rendering-method "$method" -s check.gd 2>&1 |
        grep -E "^(adapter|PASS|FAIL|DONE|SCRIPT ERROR|SHADER ERROR|ERROR)" | tee /dev/stderr | grep -q "DONE failures=0" || status=1
done
exit $status
