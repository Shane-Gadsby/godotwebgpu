#!/usr/bin/env bash
# The file input's FileDialog fallback, headless (a headless display server has no native file dialog). Exit status is check.gd's.
#   run.sh [--binary <godot>]
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../../../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
[ "${1:-}" = "--binary" ] && binary="$2"
timeout 120 "$binary" --headless --path "$here" -s res://check.gd 2>&1 | grep -E "^PASS|^FAIL|SCRIPT ERROR" || true
timeout 120 "$binary" --headless --path "$here" -s res://check.gd >/dev/null 2>&1
