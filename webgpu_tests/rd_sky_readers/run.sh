#!/usr/bin/env bash
# Fog aerial perspective as the sky's only reader, and a reflection probe under a sky brighter than 1, in Forward+ and
# Forward Mobile (tasks 946, 950). Usage: webgpu_tests/rd_sky_readers/run.sh [editor binary]
# Native Vulkan; Forward Mobile's sky and probe pictures are judged against Forward+'s. OUT=<dir> keeps the pictures.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
bin="${1:-$here/../../bin/godot.linuxbsd.editor.x86_64}"
bin="$(realpath "$bin")"
tmp="$(mktemp -d)"
trap 'rm -r "$tmp"' EXIT
out="$(realpath -m "${OUT:-$tmp/shots}")"
mkdir -p "$out/forward_plus" "$out/mobile"
cp -r "$here/project" "$tmp/project"
run=()
if [ -z "${RD_SKY_READERS_NO_XVFB:-}" ]; then
	run=(xvfb-run -a -s "-screen 0 1920x1080x24")
fi
export XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" XDG_CACHE_HOME="$tmp/cache"
draw() { # <method> <args...>
	local method="$1"
	shift
	"${run[@]}" "$bin" --path "$tmp/project" --rendering-method "$method" --rendering-driver vulkan --audio-driver Dummy -- "$@"
}
status=0
draw forward_plus "$out/forward_plus" || status=1
draw mobile "$out/mobile" "$out/forward_plus" || status=1
exit $status
