#!/usr/bin/env bash
# Forward+ sss_world_radius checks (test.gd). Needs a real GPU (Forward+ on Vulkan), drawn on a hidden display.
#   ./run.sh [editor binary]
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$HERE/../lib/silent.sh"
EDITOR="${1:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
LOG="$(mktemp)"
trap 'rm -f "$LOG"' EXIT
env -u WAYLAND_DISPLAY xvfb-run -a -s "-screen 0 1920x1080x24" timeout 300 "$EDITOR" --path "$HERE" \
    --rendering-driver vulkan --resolution 1920x1080 -s test.gd >"$LOG" 2>&1 || true
grep -E "^(adapter|PASS|FAIL|DONE|  [,a-z]|ERROR|SHADER ERROR)" "$LOG" || cat "$LOG"
rm -rf "$HERE/.godot"
grep -q "DONE failures=0" "$LOG" && ! grep -q "^ERROR.*shader\|SCRIPT ERROR\|SHADER ERROR\|at: compile_stages\|at: _compile_variant" "$LOG"
