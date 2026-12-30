#!/usr/bin/env bash
# A transparent material gets one colour pipeline, not one for each of the motion vector and separate specular variants
# that the transparent pass never draws, and is drawn with what was made for it. Needs a real Vulkan card (Forward+).
#   usage: transparent_variants.sh [engine arguments]    env: EDITOR (godot binary, default bin/godot.linuxbsd.editor.x86_64)
set -u
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE=$(cd "$(dirname "$0")" && pwd)
EDITOR=${EDITOR:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}
STATE=$(mktemp -d)
trap 'rm -r "$STATE"' EXIT
cp -r "$HERE/transparent_variants" "$STATE/project"
mkdir -p "$STATE/glcache"
env XDG_DATA_HOME="$STATE/data" XDG_CONFIG_HOME="$STATE/config" XDG_CACHE_HOME="$STATE/cache" \
	__GL_SHADER_DISK_CACHE_PATH="$STATE/glcache" \
	xvfb-run -a -s "-screen 0 1280x720x24" timeout 300 "$EDITOR" --path "$STATE/project" "$@" >"$STATE/log" 2>&1
status=$?
grep -E "^VARIANTS|^Vulkan|ERROR" "$STATE/log"
value() { sed -n "s/^VARIANTS $1=\([0-9]*\).*/\1/p" "$STATE/log" | head -1; }
opaque=$(value opaque)
transparent=$(value transparent)
draws=$(value transparent_draw_compiles)
fail=0
[ $status = 0 ] || { echo "FAIL: the project exited with $status"; fail=1; }
# Without both variants in use the count below would prove nothing.
[ "${opaque:-0}" -ge 4 ] || { echo "FAIL: the opaque material got ${opaque:-?} pipelines, so motion vectors or separate specular were not on"; fail=1; }
[ "$transparent" = 1 ] || { echo "FAIL: the transparent material got ${transparent:-?} pipelines ahead of its draw, not 1"; fail=1; }
[ "$draws" = 0 ] || { echo "FAIL: drawing the transparent material compiled ${draws:-?} more"; fail=1; }
[ $fail = 0 ] && echo PASS
exit $fail
