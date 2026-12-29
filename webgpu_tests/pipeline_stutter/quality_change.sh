#!/usr/bin/env bash
# A quality setting changed at run time (soft shadow filter) neither waits for background pipeline compiles nor makes the
# renderer build its ubershaders again. Needs a real Vulkan card (a software adapter runs Forward Mobile, also valid).
#   Forward+ only: with --rendering-method mobile the first case holds, but nothing compiles for the second.
#   usage: quality_change.sh [engine arguments]        env: EDITOR (godot binary, default bin/godot.linuxbsd.editor.x86_64)
set -u
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE=$(cd "$(dirname "$0")" && pwd)
EDITOR=${EDITOR:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}
STATE=$(mktemp -d)
trap 'rm -r "$STATE"' EXIT
cp -r "$HERE/quality_change" "$STATE/project"
mkdir -p "$STATE/glcache"
env XDG_DATA_HOME="$STATE/data" XDG_CONFIG_HOME="$STATE/config" XDG_CACHE_HOME="$STATE/cache" \
	__GL_SHADER_DISK_CACHE_PATH="$STATE/glcache" \
	xvfb-run -a -s "-screen 0 1280x720x24" timeout 600 "$EDITOR" --path "$STATE/project" "$@" >"$STATE/log" 2>&1
status=$?
grep -E "^QUALITY|^Vulkan|ERROR" "$STATE/log"
value() { sed -n "s/.*\b$1=\([0-9.]*\).*/\1/p" "$STATE/log" | head -1; }
idle=$(value idle_draw_compiles)
before=$(value busy_pending_before)
after=$(value busy_pending_after)
fail=0
[ $status = 0 ] || { echo "FAIL: the project exited with $status"; fail=1; }
[ "$idle" = 0 ] || { echo "FAIL: the change made the next frames compile ${idle:-?} ubershaders again"; fail=1; }
[ "${before:-0}" -gt 0 ] || { echo "FAIL: nothing was compiling, so the second case tested nothing"; fail=1; }
[ "${after:-0}" -gt 0 ] || { echo "FAIL: the change waited for the background compiles"; fail=1; }
[ $fail = 0 ] && echo PASS
exit $fail
