#!/usr/bin/env bash
# GTAO's bent normals and visibility bitmask on a real GPU, native Vulkan Forward+ (about a minute).
#
#   run.sh <godot editor binary> [out dir]
#   run.sh --web <godot editor binary> [out dir]     the same checks in a web export (bin/'s release template), real GPU Chrome
#
# Takes `pb lock gpu` when pb is on the PATH (PB=/path/to/pb to pick one, PB= for none). Exit 0 all checks passed and no
# error in the log, 1 otherwise.
set -uo pipefail
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
source "$HERE/../lib/silent.sh"
WEB=0
[[ "${1:-}" == --web ]] && { WEB=1; shift; }
B=${1:?usage: run.sh [--web] <godot editor binary> [out dir]}
B=$(cd "$(dirname "$B")" && pwd)/$(basename "$B")
OUT=${2:-$(mktemp -d)}
mkdir -p "$OUT/xdg/config" "$OUT/xdg/data" "$OUT/xdg/cache"
WORK=$(mktemp -d)
cp -r "$HERE/project/." "$WORK/"
rm -rf "$WORK/.godot"
sed -i "s|\.\./\.\./\.\./bin|$(cd "$HERE/../.." && pwd)/bin|" "$WORK/export_presets.cfg"
isolated() { XDG_CONFIG_HOME=$OUT/xdg/config XDG_DATA_HOME=$OUT/xdg/data XDG_CACHE_HOME=$OUT/xdg/cache "$@"; }
if [[ $WEB == 1 ]]; then
	mkdir -p "$OUT/export"
	isolated timeout 600 "$B" --headless --path "$WORK" --import >"$OUT/import.log" 2>&1
	isolated timeout 900 nice xvfb-run -a "$B" --path "$WORK" --rendering-driver vulkan --export-release Web "$OUT/export/index.html" >"$OUT/export.log" 2>&1
	[[ -f "$OUT/export/index.html" ]] || { echo "FAIL: no web export (see $OUT/export.log)"; rm -rf "$WORK"; exit 1; }
fi
# The lock is taken outside the XDG override below: pb loses its login under it.
PB=${PB-$(command -v pb || true)}
LOCK="gtao-bent-$$"
if [[ -n "$PB" ]]; then
	"$PB" lock gpu --name "$LOCK" --ttl 10m --wait --timeout 90m || { echo "no GPU lock"; exit 1; }
	trap '"$PB" unlock gpu --name "$LOCK" >/dev/null' EXIT
fi
if [[ $WEB == 1 ]]; then
	timeout -k 10 500 xvfb-run -a -s "-screen 0 1920x1080x24" node "$HERE/run_web.mjs" "$OUT/export" >"$OUT/godot.log" 2>&1
	status=$?
else
	isolated timeout 600 nice xvfb-run -a -s "-screen 0 1920x1080x24" "$B" --path "$WORK" --rendering-driver vulkan --audio-driver Dummy -- "$OUT" >"$OUT/godot.log" 2>&1
	status=$?
fi
rm -rf "$WORK"
grep -E "^(PASS|FAIL|INFO|WEB_PROBLEMS|adapter)|GTAO_TEST_DONE|^ERROR|SCRIPT ERROR|Vulkan.*-" "$OUT/godot.log"
grep -qE "^GTAO_TEST_DONE 0" "$OUT/godot.log" || status=1
grep -qE "^ERROR|SCRIPT ERROR" "$OUT/godot.log" && status=1
[[ $status == 0 ]] && echo "GTAO OK" || echo "GTAO FAIL (log in $OUT/godot.log)"
exit $status
