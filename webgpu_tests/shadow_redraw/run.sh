#!/usr/bin/env bash
# Compatibility renderer, task 864: a sun's far splits are redrawn every second or fourth frame and an omni light redraws only the
# cube faces something changed in. Counts shadow triangles and compares pictures with a full redraw.
#
#   run.sh [--binary <godot>] [--out <dir>]
#
# Needs the real card, under Xvfb, a few seconds.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
out=""
while [ $# -gt 0 ]; do
	case "$1" in
	--binary) shift; binary="$1" ;;
	--out) shift; out="$1" ;;
	*) echo "unknown option $1" >&2; exit 64 ;;
	esac
	shift
done
[ -n "$out" ] || out="$(mktemp -d)"
mkdir -p "$out"
out="$(realpath "$out")"
project="$out/project"
rm -rf "$project"
cp -r "$here/project" "$project"
export XDG_CONFIG_HOME="$out/config" XDG_DATA_HOME="$out/data" XDG_CACHE_HOME="$out/cache"
# A Compatibility run on a PRIME machine draws on llvmpipe unless it asks for the card.
command -v nvidia-smi >/dev/null && export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
log="$out/run.log"
xvfb-run -a -s "-screen 0 1280x720x24" "$binary" --path "$project" --audio-driver Dummy --rendering-method gl_compatibility \
		--rendering-driver opengl3 >"$log" 2>&1 || true
grep -E "^(check|RESULT|ERROR|WARNING|SCRIPT ERROR)|Using Device" "$log" || true
failed=0
grep -q "^RESULT PASS" "$log" || failed=1
if grep -qE "^(SCRIPT )?ERROR" "$log"; then
	echo "errors in $log"
	failed=1
fi
exit $failed
