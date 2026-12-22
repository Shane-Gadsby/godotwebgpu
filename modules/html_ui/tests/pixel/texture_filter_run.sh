#!/usr/bin/env bash
# The texture filter check (task 580): a real window under Xvfb on Vulkan, a few seconds. OUT=<dir> keeps the pictures.
#   texture_filter_run.sh [<godot editor binary>]
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
binary="${1:-$(cd "$here/../../../.." && pwd)/bin/godot.linuxbsd.editor.x86_64}"
[ -x "$binary" ] || binary="$(cd "$here/../../../.." && pwd)/bin/godot.linuxbsd.editor.dev.x86_64"
log="$(mktemp)"
xvfb-run -a -s "-screen 0 800x600x24" timeout 120 "$binary" --path "$here" --rendering-driver vulkan --rendering-method forward_plus \
	-s res://texture_filter_check.gd -- ${OUT:-} >"$log" 2>&1
code=$?
grep -E "^ok|^FAIL|^texture_filter_check|SCRIPT ERROR|^ERROR" "$log"
rm -f "$log"
exit $code
