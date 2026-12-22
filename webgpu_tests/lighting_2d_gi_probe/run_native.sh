#!/usr/bin/env bash
# 2D lighting phase 7 (board task 544): the radiance cascade GI probe, natively (Vulkan Forward+) on a hidden Xvfb display.
# Prints the timing table and the leak and error numbers (summarize.py) and keeps result.json and one picture per configuration
# in OUT. Hold the gpu lock around it (pb lock gpu --max 10m): it renders for about a minute.
#
#   run_native.sh [probe arguments]    e.g. --rounds 3 --only half_c5,half_c5_fix --reps 4
#   EDITOR_BIN overrides the editor, OUT the scratch folder.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
OUT="${OUT:-$(mktemp -d)}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR (set EDITOR_BIN)" >&2; exit 1; }
if [[ -z "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]]; then
	exec xvfb-run -a -s "-screen 0 1280x720x24" "$0" "$@"
fi
mkdir -p "$OUT/config" "$OUT/data" "$OUT/cache"
export XDG_CONFIG_HOME="$OUT/config" XDG_DATA_HOME="$OUT/data" XDG_CACHE_HOME="$OUT/cache"
rm -rf "$OUT/project" && cp -r "$HERE/project" "$OUT/project"
"$EDITOR" --headless --path "$OUT/project" --import >/dev/null 2>&1 || true
timeout "${TIMEOUT:-900}" "$EDITOR" --path "$OUT/project" --rendering-driver vulkan --resolution 640x360 --audio-driver Dummy -- --out "$OUT/out" "$@" >"$OUT/run.log" 2>&1
rc=$?
grep -E "GIPROBE_(INFO|FAIL|PROGRESS)|ERROR" "$OUT/run.log" | head -20
[[ -f "$OUT/out/result.json" ]] || { echo "no result.json (rc=$rc, see $OUT/run.log)"; exit 1; }
python3 -I "$HERE/summarize.py" "$OUT/out/result.json"
echo "results in $OUT/out"
