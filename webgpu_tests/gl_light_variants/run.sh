#!/usr/bin/env bash
# The Compatibility renderer chooses lighting variants per view, not per object (task 847): project/main.gd moves lights,
# decals and objects (into a reflection probe) and counts the programs built; see there.
# Usage: webgpu_tests/gl_light_variants/run.sh [editor binary]. LIGHT_VARIANTS_OUT=<dir> keeps the pictures. ~20 s under Xvfb.
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${1:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
[[ -x "$GODOT" ]] || { echo "run.sh: editor $GODOT not found"; exit 1; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp -r "$HERE/project" "$WORK/project"
mkdir -p "$WORK/data" "$WORK/config" "$WORK/cache" "${LIGHT_VARIANTS_OUT:=$WORK/out}"
export XDG_DATA_HOME="$WORK/data" XDG_CONFIG_HOME="$WORK/config" XDG_CACHE_HOME="$WORK/cache"
source "$HERE/../lib/silent.sh"
timeout 600 xvfb-run -a -s "-screen 0 1280x720x24" "$GODOT" --path "$WORK/project" --rendering-method gl_compatibility \
	--rendering-driver opengl3 --audio-driver Dummy --resolution 640x360 -- --out="$(realpath "$LIGHT_VARIANTS_OUT")" 2>&1 | tee "$WORK/log"
status=${PIPESTATUS[0]}
if ! grep -q '^RESULT: 0 failed' "$WORK/log" || grep -qE 'SHADER ERROR|^ERROR' "$WORK/log"; then
	echo "gl_light_variants: FAILED"
	exit 1
fi
exit "$status"
