#!/usr/bin/env bash
# Runs a Godot project on a hidden Xvfb display with GODOT_PIPELINE_LOG set, and Godot's pipeline cache and NVIDIA's
# shader cache redirected into $STATE, so a "cold" run never touches the user's own caches.
#   usage: run.sh <label> <cold|pcold|warm> [godot args after --path .]
#   env:   EDITOR (godot binary, default bin/godot.linuxbsd.editor.dev.x86_64), GAME (project dir), APPNAME (the
#          project's config/name, for user://), STATE (cache root), OUT (logs), FAMILY (which cache set; a warm run
#          reuses its family's), SHADER_SRC (pcold: the family whose shader_cache to copy)
#   cold  = nothing cached (GLSL to SPIR-V, Godot's pipeline cache and NVIDIA's cache all empty)
#   pcold = shader_cache kept, pipeline caches empty: a shipped game with baked shaders on its first launch
#   warm  = everything the previous run of this family left
# The log (OUT/<label>.pso.tsv) is read by analyze.py (frame times, foreground compiles), toggles_report.py and plot.py.
set -u
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
label=$1
mode=$2
shift 2
HERE=$(cd "$(dirname "$0")" && pwd)
EDITOR=${EDITOR:-$HERE/../../bin/godot.linuxbsd.editor.dev.x86_64}
GAME=${GAME:?set GAME to the project directory}
APPNAME=${APPNAME:?set APPNAME to the project name}
STATE=${STATE:-/tmp/pipeline_stutter/state}
OUT=${OUT:-/tmp/pipeline_stutter/logs}
FAMILY=${FAMILY:-$label}
ST=$STATE/$FAMILY
UD="$ST/xdg/godot/app_userdata/$APPNAME"
if [ "$mode" = cold ]; then rm -rf "$ST"; fi
if [ "$mode" = pcold ]; then
	rm -rf "$ST"
	mkdir -p "$UD"
	cp -r "$STATE/${SHADER_SRC:?set SHADER_SRC}/xdg/godot/app_userdata/$APPNAME/shader_cache" "$UD/"
fi
mkdir -p "$UD" "$ST/glcache" "$OUT"
cd "$GAME" || exit 1
env XDG_DATA_HOME="$ST/xdg" XDG_CACHE_HOME="$ST/cache" __GL_SHADER_DISK_CACHE_PATH="$ST/glcache" __GL_SHADER_DISK_CACHE_SKIP_CLEANUP=1 \
	GODOT_PIPELINE_LOG="$OUT/$label.pso.tsv" \
	xvfb-run -a -s "-screen 0 ${RES:-1920x1080}x24" timeout 900 "$EDITOR" --path . --resolution "${RES:-1920x1080}" "$@" >"$OUT/$label.log" 2>&1
echo "exit $? $OUT/$label.pso.tsv"
