#!/usr/bin/env bash
# Runs `godot --headless --html-check` on a scratch copy of project/ (a page with a missing style sheet, dropped CSS and an invalid selector,
# and a clean one) and checks the exit codes and the output (tasks 653 and 646). Headless, a few seconds.
# Usage: modules/html_ui/tests/html_check/run.sh [editor binary]
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../../../.." && pwd)"
editor="$(realpath "${1:-$root/bin/godot.linuxbsd.editor.x86_64}")"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
cp -r "$here/project" "$work/project"
cd "$work/project"

failed=0
check() { # <label> <expected exit code> <output must contain>... -- <arguments>
	local label="$1" want="$2" code=0 out
	shift 2
	local needles=()
	while [ "$1" != "--" ]; do needles+=("$1"); shift; done
	shift
	out="$(timeout 120 "$editor" --headless --path "$work/project" "$@" 2>&1)" || code=$?
	local bad=""
	[ "$code" -eq "$want" ] || bad="exit code $code, wanted $want"
	for n in "${needles[@]}"; do
		grep -qF -- "$n" <<<"$out" || bad="$bad; output lacks '$n'"
	done
	if [ -n "$bad" ]; then
		failed=1
		echo "FAIL $label: $bad"
		echo "$out" | head -40 | sed 's/^/    /'
	else
		echo "ok   $label"
	fi
}

check "the whole project: errors found, exit 1" 1 \
	"res://ui/bad.html:3:" "nothere.css" "res://ui/bad.html:5:" "colour" "res://ui/bad.html:6:" "invalid selector" "error(s)" \
	-- --html-check
check "one clean page: exit 0" 0 "0 error(s)" -- --html-check res://ui/good.html --size=1920x1080 --size=640x480
check "a file system path works too" 1 "res://ui/bad.html:3:" -- --html-check ui/bad.html
check "json output" 1 '"severity": "error"' '"file": "res://ui/bad.html"' '"line": 3' -- --html-check --json
check "static only" 1 "res://ui/bad.html:3:" -- --html-check --static
check "a wrong size is a wrong command line: exit 1 and says so" 1 "expected --size" -- --html-check --size=big
exit "$failed"
