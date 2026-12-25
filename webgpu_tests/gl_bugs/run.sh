#!/usr/bin/env bash
# The eight small Compatibility (OpenGL 3) bugs of board task 907, natively: project/main.gd has one case for each.
#
#   run.sh [editor binary]
#
# Two of them only show in a browser (run_web.sh): the half-float fallback for RGBA16 needs a device without norm16 and float filtering,
# and the compressed array's heap upload is Emscripten's. Their native cases check that the pictures stay right.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
if [[ -z "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]]; then
	exec xvfb-run -a -s "-screen 0 1280x720x24" "$0" "$@"
fi
work="$(mktemp -d)"
cp -r "$HERE/project" "$work/project"
mkdir -p "$work/config" "$work/data" "$work/cache"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
timeout 120 "$EDITOR" --path "$work/project" --rendering-method gl_compatibility --rendering-driver opengl3 >"$work/log" 2>&1
status=$?
grep -E "^GLBUG|OpenGL API" "$work/log"
if ! grep -q "^GLBUG done" "$work/log"; then
	echo "the run did not finish (status $status); log: $work/log" >&2
	tail -20 "$work/log" >&2
	exit 1
fi
echo "log: $work/log"
exit $status
