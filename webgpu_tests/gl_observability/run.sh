#!/usr/bin/env bash
# What the Compatibility renderer says about itself (board task 840), natively: the pipeline compilation counters and the
# "PSSM splits", "decal atlas" and "draw redraws" debug views. The GPU time of a WebGL 2 export is checked by run_web.sh
# (natively it was always there).
#
#   run.sh [editor binary]
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
if [[ -z "${GL_OBSERVABILITY_XVFB:-}" ]]; then
	GL_OBSERVABILITY_XVFB=1 exec xvfb-run -a -s "-screen 0 1280x720x24" "$0" "$@"
fi
work="$(mktemp -d)"
cp -r "$HERE/project" "$work/project"
mkdir -p "$work/config" "$work/data" "$work/cache"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
status=0
for case in counters views redraw; do
	flags=()
	[[ $case == redraw ]] && flags=(--debug-canvas-item-redraw)
	timeout 180 "$EDITOR" --path "$work/project" --rendering-method gl_compatibility --rendering-driver opengl3 "${flags[@]}" -- --case="$case" >"$work/$case.log" 2>&1
	grep -E "^GLOBS" "$work/$case.log"
	if ! grep -q "^GLOBS done $case, 0 failed" "$work/$case.log"; then
		echo "case $case failed or did not finish; log: $work/$case.log" >&2
		grep -m5 -A3 "ERROR" "$work/$case.log" >&2
		status=1
	fi
done
echo "logs: $work"
exit $status
