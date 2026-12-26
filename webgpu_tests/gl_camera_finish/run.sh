#!/usr/bin/env bash
# Camera noise reduction and sharpening (tasks 897 and 958): the pictures against the square kernels worked out on the
# CPU. Usage: webgpu_tests/gl_camera_finish/run.sh [editor binary]
# Draws with Compatibility; METHOD=forward_plus or mobile draws and checks the same ones with that renderer.
# OUT=<dir> keeps the pictures; REF=<dir of such pictures> also prints the mean difference from them.
# count.mjs counts Compatibility's fetches in a web export.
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
ref="${REF:+$(realpath "$REF")}"
cp -r "$here/project" "$tmp/project"
export XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" XDG_CACHE_HOME="$tmp/cache"
xvfb-run -a -s "-screen 0 1920x1080x24" "$bin" --path "$tmp/project" --rendering-method "$method" --rendering-driver "$driver" --audio-driver Dummy -- "$(realpath "$out")" "$ref"
