#!/usr/bin/env bash
# The Custom tonemapper with HDR output, natively (X11 has no HDR display, so the peak is forced with
# GODOT_FORCE_OUTPUT_MAX_VALUE): hdr_output.gd reads the tonemapped frame back and compares it with a model of the
# curve, on Forward+ and Forward Mobile, at SDR white (1) and at a peak of 4. Runs on its own Xvfb, with an editor
# built from this tree (the hook is DEBUG_ENABLED only).
#
#   ./run.sh [editor binary] [out dir]
#
# Exit 0 when every check passes. <out dir>/<method>_max<M>.txt holds every sample, to diff two builds byte for byte.
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}}"
OUT="${2:-$HERE/out}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }
# Always on its own Xvfb, so no window opens on the desktop (HDR_OUTPUT_ON_DESKTOP=1 opts out).
if [[ -z "${HDR_OUTPUT_IN_XVFB:-}" && -z "${HDR_OUTPUT_ON_DESKTOP:-}" ]]; then
    HDR_OUTPUT_IN_XVFB=1 exec xvfb-run -a -s "-screen 0 1920x1080x24" "$0" "$@"
fi
export PULSE_SINK="${PULSE_SINK:-claude_silent}"
if [[ ! -d "$HERE/.godot" ]]; then
    "$EDITOR" --headless --path "$HERE" --import >/dev/null 2>&1 || true
fi
mkdir -p "$OUT"
status=0
for method in forward_plus mobile; do
    for max in 1 4; do
        echo "== $method max=$max"
        log="$(mktemp)"
        GODOT_FORCE_OUTPUT_MAX_VALUE=$max timeout 180 "$EDITOR" --path "$HERE" --rendering-driver vulkan --rendering-method "$method" \
            --resolution 64x64 -- --out="$OUT/${method}_max${max}.txt" >"$log" 2>&1 || true
        grep -E "^HDROUT (FAIL|DONE|INFO)" "$log" || true
        grep -q "^HDROUT DONE failures=0 " "$log" || { status=1; grep -vE "^HDROUT" "$log" | head -5; }
        rm -f "$log"
    done
done
exit $status
