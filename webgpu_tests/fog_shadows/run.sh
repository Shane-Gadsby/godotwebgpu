#!/usr/bin/env bash
# Forward+ volumetric fog receives omni, spot and sun shadows (board task 1022). Usage: webgpu_tests/fog_shadows/run.sh [editor binary]
# Native Vulkan only: Forward Mobile draws no volumetric fog. OUT=<dir> keeps the pictures.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
bin="$(realpath "${1:-$here/../../bin/godot.linuxbsd.editor.x86_64}")"
tmp="$(mktemp -d)"
trap 'rm -r "$tmp"' EXIT
out="$(realpath -m "${OUT:-$tmp/shots}")"
mkdir -p "$out"
cp -r "$here/project" "$tmp/project"
export XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" XDG_CACHE_HOME="$tmp/cache"
timeout 600 xvfb-run -a -s "-screen 0 1920x1080x24" "$bin" --path "$tmp/project" --rendering-method forward_plus --rendering-driver vulkan --audio-driver Dummy -- "$out"
