#!/usr/bin/env bash
# GDExtension probe (task 642): a godot-cpp extension makes an HtmlView, loads a page, binds a C++ model, handles on:click and reads
# elements, all through the extension API. Builds the extension against this editor's own `--dump-extension-api` and runs it headless.
# Usage: modules/html_ui/tests/gdextension/run.sh [editor binary]   (needs network once, to fetch godot-cpp into third_party/)
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../../../.." && pwd)"
editor="$(realpath "${1:-$root/bin/godot.linuxbsd.editor.x86_64}")"
# The godot-cpp commit this was written and run against (master of 2026-12-10, which supports api_version 4.8).
godot_cpp_commit=7d69bf214ce5f4bd2a75ce9047f606bdd536e679
godot_cpp="${GODOT_CPP:-$here/third_party/godot-cpp}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"

if [ ! -f "$godot_cpp/SConstruct" ]; then
	mkdir -p "$godot_cpp"
	git -C "$godot_cpp" init -q
	git -C "$godot_cpp" fetch -q --depth 1 https://github.com/godotengine/godot-cpp "$godot_cpp_commit"
	git -C "$godot_cpp" checkout -q FETCH_HEAD
fi

# The bindings come from the API this very editor reports, so a class or method the fork added is in them.
mkdir -p "$work/dump" "$here/build"
(cd "$work/dump" && "$editor" --headless --no-header --dump-extension-api --quit >/dev/null 2>&1)
test -s "$work/dump/extension_api.json" || { echo "FAIL: the editor wrote no extension_api.json"; exit 1; }
cp "$work/dump/extension_api.json" "$here/build/extension_api.json"

(cd "$here" && scons -f "$here/probe.scons" -j"${JOBS:-4}" platform=linux arch=x86_64 target=template_debug dev_build=no debug_symbols=no \
	custom_api_file="$here/build/extension_api.json" godot_cpp="$godot_cpp" >"$work/scons.log" 2>&1) || { tail -40 "$work/scons.log"; echo "FAIL: build"; exit 1; }

project="$work/project"
mkdir -p "$project"
cp "$here"/project/* "$project/"
cp "$here"/build/libhtml_ui_probe.linux.template_debug.x86_64.so "$project/"
# The first import registers the new extension and the editor aborts on it; the second one is clean.
for _ in 1 2; do (timeout 120 "$editor" --headless --no-header --path "$project" --import >/dev/null 2>&1 || true) 2>/dev/null; done
code=0
timeout 120 "$editor" --headless --no-header --path "$project" --quit-after 3000 -s res://probe.gd >"$work/log" 2>&1 || code=$?
grep "CHECK\|HTML_UI_PROBE" "$work/log" || true
if [ "$code" -ne 0 ] || ! grep -q "HTML_UI_PROBE_FAILURES=0" "$work/log" || grep -q "SCRIPT ERROR\|Parse Error\|ERROR:" "$work/log"; then
	echo "FAIL gdextension probe (exit $code)"
	head -60 "$work/log" | sed 's/^/    /'
	exit 1
fi
echo "ok   gdextension probe"
