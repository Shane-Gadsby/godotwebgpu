#!/usr/bin/env bash
# A canvas material whose program does not link must not take the item off the screen (task 983): on the Compatibility
# renderer a CanvasGroup with such a material shows its children, and a plain item draws as if it had none. Native
# OpenGL 3 on a hidden display, which fails the link the same way a browser does.
#   webgpu_tests/gl_failed_material/run.sh [editor binary]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
EDITOR="${1:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
cp -r "$HERE/project" "$W/project"
export XDG_CONFIG_HOME="$W/config" XDG_DATA_HOME="$W/data" XDG_CACHE_HOME="$W/cache"
timeout 120 "$EDITOR" --headless --path "$W/project" --import >"$W/import.log" 2>&1
timeout 120 xvfb-run -a -s "-screen 0 1280x720x24" "$EDITOR" --path "$W/project" --rendering-driver opengl3 --audio-driver Dummy >"$W/run.log" 2>&1
code=$?
grep -E "FAILED-MATERIAL|linking failed" "$W/run.log" | head -5
if [[ $code != 0 ]] || ! grep -q "linking failed" "$W/run.log"; then
	echo "FAIL gl_failed_material (exit $code)"
	exit 1
fi
echo "ok   gl_failed_material"
