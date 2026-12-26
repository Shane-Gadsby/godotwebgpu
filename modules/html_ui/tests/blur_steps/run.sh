#!/usr/bin/env bash
# A blur whose radius lies exactly on a mip level step draws without stripes: 8 px and 7.99 px give the same picture (probe.gd).
# Windowed under Xvfb (a few seconds).
#
#   run.sh [<godot editor binary>] [gl_compatibility|mobile]
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
binary="${1:-$here/../../../../bin/godot.linuxbsd.editor.x86_64}"
renderer="${2:-gl_compatibility}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
cp "$here/project.godot" "$here/probe.gd" "$work/"
XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache" xvfb-run -a -s "-screen 0 800x600x24" \
	timeout 120 "$binary" --path "$work" --audio-driver Dummy --rendering-method "$renderer" --resolution 400x300 -s res://probe.gd
