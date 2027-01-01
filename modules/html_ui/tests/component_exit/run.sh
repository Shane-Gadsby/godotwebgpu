#!/usr/bin/env bash
# A component script registered with HtmlView.register_component_source and never unregistered must not break the exit (task 751).
# The registry used to hold the Ref<Script> in a static map that was freed at process exit, after the script languages were gone:
# a C# script crashed there (signal 11, exit 139). This runs the GDScript case headless on any editor; with a mono editor as the
# second argument it also runs the C# one through modules/html_ui/tests/csharp/run.sh (which does not unregister either).
# Usage: modules/html_ui/tests/component_exit/run.sh [editor binary] [mono editor binary]
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../../../.." && pwd)"
editor="$(realpath "${1:-$root/bin/godot.linuxbsd.editor.x86_64}")"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
cp -r "$here/project" "$work/project"
"$editor" --headless --no-header --path "$work/project" --import >"$work/import.log" 2>&1 || true
code=0
timeout 120 "$editor" --headless --no-header --path "$work/project" >"$work/log" 2>&1 || code=$?
if [ "$code" -ne 0 ] || ! grep -q "HTML_UI_COMPONENT_EXIT_OK=true" "$work/log"; then
	echo "FAIL component exit, GDScript (exit $code)"
	head -40 "$work/log" | sed 's/^/    /'
	exit 1
fi
echo "ok   GDScript component never unregistered, exit 0"
if [ -n "${2:-}" ]; then
	"$here/../csharp/run.sh" "$2"
fi
