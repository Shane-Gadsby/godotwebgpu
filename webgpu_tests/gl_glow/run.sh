#!/usr/bin/env bash
# Glow follows its settings in the Compatibility renderer (task 894). Usage: webgpu_tests/gl_glow/run.sh [editor binary]
# OUT=<dir> keeps the pictures; METHOD=forward_plus or mobile draws the same ones with that renderer, to compare by eye.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
bin="${1:-$here/../../bin/godot.linuxbsd.editor.x86_64}"
bin="$(realpath "$bin")"
method="${METHOD:-gl_compatibility}"
driver=vulkan
[ "$method" = gl_compatibility ] && driver=opengl3
tmp="$(mktemp -d)"
trap 'rm -r "$tmp"' EXIT
out="${OUT:-$tmp/shots}"
mkdir -p "$out"
cp -r "$here/project" "$tmp/project"
run=()
if [ -z "${GL_GLOW_NO_XVFB:-}" ]; then
	run=(xvfb-run -a -s "-screen 0 1920x1080x24")
fi
export XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" XDG_CACHE_HOME="$tmp/cache"
"${run[@]}" "$bin" --path "$tmp/project" --rendering-method "$method" --rendering-driver "$driver" --audio-driver Dummy -- "$(realpath "$out")"
