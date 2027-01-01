#!/usr/bin/env bash
# modules/html_ui/tests/gdextension_port/run.sh: does godot-htmlui-gdextension (modules/html_ui built for stock Godot 4.8
# as a GDExtension, a repository of its own) still build against this tree? It compiles the extension's whole file list
# against this module, then loads the library in stock Godot, so a change here that only the port cannot take is seen.
#
#   GDEXT        the extension's checkout (default: godot-htmlui-gdextension beside this repository)
#   BUILD_DIR    where it is built; kept between runs (default: ~/.cache/html_ui_gdextension_port)
#   STOCK_GODOT  stock 4.8 editor for the load check (default: ../editors/4.8-stable beside this repository)
#   JOBS         compile jobs (default 4)
#
# The checkout is copied into BUILD_DIR and built there: neither it nor this tree is written into.
# Exit: 0 passed, 1 failed, 2 nothing to check it with.
set -uo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
tree=$(cd "$here/../../../.." && pwd)
# A worktree of the pool sits beside the main tree, so "beside this repository" is the same folder for both.
gdext=${GDEXT:-$tree/../godot-htmlui-gdextension}
build=${BUILD_DIR:-${XDG_CACHE_HOME:-$HOME/.cache}/html_ui_gdextension_port}
stock=${STOCK_GODOT:-$tree/../editors/4.8-stable/Godot_v4.8-stable_linux.x86_64}
jobs=${JOBS:-4}

[ -f "$gdext/SConstruct" ] || { echo "gdextension_port: no extension checkout at $gdext (set GDEXT)" >&2; exit 2; }
[ -f "$gdext/thirdparty/godot-cpp/SConstruct" ] || { echo "gdextension_port: godot-cpp is not checked out in $gdext" >&2; exit 2; }

mkdir -p "$build"
rsync -a --delete --exclude .git --exclude /obj --exclude /gen --exclude '/addons/html_ui/bin/*' --exclude /tests/results \
	--exclude '.sconsign*' --exclude '*.os' --exclude '*.o' "$gdext/" "$build/" || exit 1

# shellcheck disable=SC1091
source "$tree/misc/scripts/ccache_env.sh"
if ! (cd "$build" && nice scons engine="$tree" target=editor -j"$jobs") >"$build/build.log" 2>&1; then
	grep -E "error:|Error |Traceback|port_sources:|ValueError" "$build/build.log" | head -20
	echo "FAIL gdextension_port: the extension does not build against $tree (log: $build/build.log)"
	exit 1
fi
echo "gdextension_port: built"

if [ ! -x "$stock" ]; then
	echo "SKIP gdextension_port: load check, no stock Godot at $stock (set STOCK_GODOT)"
	exit 0
fi
# A symbol the engine does not give an extension shows only when the library is loaded.
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/p/addons" "$tmp/p/.godot" "$tmp/config" "$tmp/data" "$tmp/cache"
export XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" XDG_CACHE_HOME="$tmp/cache"
printf 'config_version=5\n' >"$tmp/p/project.godot"
cp -r "$build/addons/html_ui" "$tmp/p/addons/"
echo "res://addons/html_ui/html_ui.gdextension" >"$tmp/p/.godot/extension_list.cfg"
cat >"$tmp/p/load.gd" <<'GD'
extends SceneTree

func _initialize() -> void:
	if not ClassDB.class_exists("HtmlView"):
		print("load: no HtmlView class")
		quit(1)
		return
	var view: Control = ClassDB.instantiate("HtmlView")
	view.size = Vector2(200, 100)
	root.add_child(view)
	view.call("load_html_string", "<style>p { color: red }</style><p id=a>Hello</p>")
	await process_frame
	await process_frame
	var p: Object = view.call("get_element_by_id", "a")
	if p == null:
		print("load: the page has no element")
		quit(1)
		return
	view.queue_free()
	await process_frame
	print("load: ok")
	quit(0)
GD
timeout 120 "$stock" --headless --audio-driver Dummy --path "$tmp/p" -s res://load.gd >"$build/load.log" 2>&1
code=$?
if [ $code -ne 0 ] || ! grep -q "^load: ok" "$build/load.log" || grep -qE "SCRIPT ERROR|Parse Error|undefined symbol|Can't open dynamic library" "$build/load.log"; then
	tail -20 "$build/load.log"
	echo "FAIL gdextension_port: stock Godot cannot use the library (exit $code, log: $build/load.log)"
	exit 1
fi
echo "ok gdextension_port"
