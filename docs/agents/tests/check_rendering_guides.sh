#!/usr/bin/env bash
# Checks the agent guides in docs/agents against the engine: the code blocks marked "gdscript check" run, every API name
# and project setting named in backticks exists, every default listed in a "defaults" block is the engine's default, and
# every web export option named exists in the export plugin. Headless, about a minute at most.
# Usage: docs/agents/tests/check_rendering_guides.sh [editor binary]
#        GUIDES=<dir> checks the guides in another folder (used to prove the checker can fail).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../../.." && pwd)"
editor="$(realpath "${1:-$root/bin/godot.linuxbsd.editor.x86_64}")"
guides="${GUIDES:-$root/docs/agents}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
project="$work/project"
failed=0
python3 "$here/extract.py" "$guides" "$project" "$root" || failed=1
cp "$here/check_guides.gd" "$project/"
log="$work/log"
code=0
timeout 120 "$editor" --headless --no-header --path "$project" --quit-after 3000 -s res://check_guides.gd >"$log" 2>&1 || code=$?
grep -v "^Godot Engine\|^$" "$log" | head -80
if [ "$code" -ne 0 ] || grep -q "SCRIPT ERROR\|Parse Error\|^ERROR:" "$log"; then
	failed=1
	echo "FAILED (exit $code)"
else
	echo "all guides check out"
fi
exit "$failed"
