#!/usr/bin/env bash
# The Custom tonemapper's ACEScg working space (board task 1097): main.gd reads the tonemapped frame back for a ramp of
# saturated and neutral HDR colours and compares it with a model of the chain (mean dE under 0.3, worst under 1.0), on
# Forward+, Forward Mobile and Compatibility, and once on Forward+ with HDR output (peak 4). A control run leaves the
# working space at Rec. 709 and must fail. Runs on its own Xvfb, with an editor built from this tree.
#
#   ./run.sh [editor binary] [out dir]
#
# Exit 0 when every check passes. <out dir>/<run>.txt holds every sample.
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}}"
OUT="${2:-$HERE/out}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }
# Always on its own Xvfb, so no window opens on the desktop.
if [[ -z "${TWS_IN_XVFB:-}" ]]; then
    TWS_IN_XVFB=1 exec xvfb-run -a -s "-screen 0 1920x1080x24" "$0" "$@"
fi
export PULSE_SINK="${PULSE_SINK:-claude_silent}"
if [[ ! -d "$HERE/.godot" ]]; then
    "$EDITOR" --headless --path "$HERE" --import >/dev/null 2>&1 || true
fi
mkdir -p "$OUT"
status=0
run() { # name, expect (pass|fail), peak, engine args...
    local name="$1" expect="$2" peak="$3"
    shift 3
    echo "== $name (must $expect)"
    local log result=fail
    log="$(mktemp)"
    local user=("--out=$OUT/$name.txt")
    [[ "$expect" == fail ]] && user+=("--working-space=rec709")
    GODOT_FORCE_OUTPUT_MAX_VALUE=$peak timeout 600 "$EDITOR" --path "$HERE" "$@" --resolution 64x64 -- "${user[@]}" >"$log" 2>&1 || true
    grep -E "^TWS (FAIL|DONE|PASS)" "$log" || true
    grep -q "^TWS DONE failures=0$" "$log" && result=pass
    if [[ "$result" != "$expect" ]] || ! grep -q "^TWS DONE" "$log"; then
        status=1
        echo "-- $name: expected $expect, got $result"
        grep -vE "^TWS" "$log" | head -10
    fi
    rm -f "$log"
}
run forward_plus pass 1 --rendering-driver vulkan --rendering-method forward_plus
run forward_plus_hdr pass 4 --rendering-driver vulkan --rendering-method forward_plus
run mobile pass 1 --rendering-driver vulkan --rendering-method mobile
run compatibility pass 1 --rendering-driver opengl3 --rendering-method gl_compatibility
run control_rec709 fail 1 --rendering-driver vulkan --rendering-method forward_plus
exit $status
