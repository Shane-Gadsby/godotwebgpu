#!/usr/bin/env bash
# Shaders in CSS in a web export, on the real card (WebGPU Forward+) and the software adapter (Forward Mobile).
#
#   web/run.sh [--template <web template zip>] [--binary <godot>] [real|software]...
#
# Needs a web template built from this tree (scons platform=web target=template_release dlink_enabled=no webgpu=yes opengl3=no threads=no:
# bin/godot.web.template_release.wasm32.nothreads.zip) and the editor of the same tree. Exports the fixtures and shaders to a scratch
# folder, loads them in Chrome (../../pixel/resources_web/web_run.mjs) and compares the flat points of web_points.json.
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../../../../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
template="$repo/bin/godot.web.template_release.wasm32.nothreads.zip"
modes=()
while [ $# -gt 0 ]; do
	case "$1" in
	--binary) shift; binary="$1" ;;
	--template) shift; template="$1" ;;
	real | software) modes+=("$1") ;;
	*) echo "unknown argument $1" >&2; exit 64 ;;
	esac
	shift
done
[ ${#modes[@]} -eq 0 ] && modes=(real software)
[ -f "$template" ] || { echo "no web template at $template" >&2; exit 66; }
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
cp "$here"/project.godot "$here"/main.tscn "$here"/web_check.gd "$here"/web_points.json "$work"/
cp -r "$here/../fixtures" "$here/../shaders" "$here/../art" "$work"/
sed "s|@TEMPLATE@|$template|" "$here/export_presets.cfg.in" > "$work/export_presets.cfg"
mkdir -p "$work/out"
godot() { XDG_DATA_HOME="$work/xdg" XDG_CONFIG_HOME="$work/xdg" XDG_CACHE_HOME="$work/xdg" "$binary" --headless --path "$work" "$@"; }
godot --import > /dev/null 2>&1
godot --export-release "Web" out/index.html > "$work/export.log" 2>&1 || { tail -5 "$work/export.log"; exit 1; }
status=0
for m in "${modes[@]}"; do
	echo "== $m"
	if [ "$m" = real ]; then
		timeout 300 xvfb-run -a -s "-screen 0 1280x800x24" node "$here/../../pixel/resources_web/web_run.mjs" "$work/out" real || status=1
	else
		timeout 300 node "$here/../../pixel/resources_web/web_run.mjs" "$work/out" software || status=1
	fi
done
exit $status
