#!/usr/bin/env bash
# Checks docs/HTML-UI-Agent-Guide.md against the engine: its code blocks run, its CSS lists and API names are true. Headless, a few seconds.
# Usage: modules/html_ui/tests/agent_guide/run.sh [editor binary]   (GUIDE=<file> checks another copy of the guide)
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../../../.." && pwd)"
editor="$(realpath "${1:-$root/bin/godot.linuxbsd.editor.x86_64}")"
guide="${GUIDE:-$root/modules/html_ui/docs/HTML-UI-Agent-Guide.md}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
project="$work/project"
python3 "$here/extract.py" "$guide" "$project"
cp "$here/check_guide.gd" "$project/"

failed=0
run() { # <label> <script> [arguments]
	local label="$1" script="$2" log="$work/log" code=0
	shift 2
	timeout 120 "$editor" --headless --no-header --path "$project" --quit-after 5000 -s "$script" -- "$@" >"$log" 2>&1 || code=$?
	# A script that does not parse, or stops on an error, never reaches its own quit(1).
	if [ "$code" -ne 0 ] || grep -q "SCRIPT ERROR\|Parse Error" "$log"; then
		failed=1
		echo "FAIL $label (exit $code)"
		head -60 "$log" | sed 's/^/    /'
	else
		echo "ok   $label"
	fi
}

timeout 120 "$editor" --headless --no-header --path "$project" --import >/dev/null 2>&1 || true
# The page check (section 2) is a command line argument: it needs no script in the project. Exit 0 is a clean page.
check_page() { # <label> <arguments of --html-check>
	local label="$1" log="$work/log" code=0
	shift
	timeout 120 "$editor" --headless --no-header --path "$project" --html-check "$@" >"$log" 2>&1 || code=$?
	if [ "$code" -ne 0 ]; then
		failed=1
		echo "FAIL $label (exit $code)"
		head -60 "$log" | sed 's/^/    /'
	else
		echo "ok   $label"
	fi
}
check_page "page check of the example screen" res://ui/shop.html --size=1280x720 --size=1920x1080
run "example test" res://tests/test_shop.gd
run "CSS lists, API names, screens, drag and drop" res://check_guide.gd
exit "$failed"
