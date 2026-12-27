#!/usr/bin/env bash
# Histogram auto exposure and the adaptation speeds in stops (board task 1100): main.gd compares the settled exposure of
# three HDR frames with the trimmed-mean rule (within 0.1 stop) and the speeds with their rates, on Forward+; the speeds
# also on Compatibility (its auto exposure meters Average only). A control metering Average must fail the histogram
# checks. Runs on its own Xvfb, with an editor built from this tree.
#
#   ./run.sh [editor binary]
#
# Exit 0 when every check passes.
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }
# Always on its own Xvfb, so no window opens on the desktop.
if [[ -z "${AEH_IN_XVFB:-}" ]]; then
    AEH_IN_XVFB=1 exec xvfb-run -a -s "-screen 0 1920x1080x24" "$0" "$@"
fi
export PULSE_SINK="${PULSE_SINK:-claude_silent}"
if [[ ! -d "$HERE/.godot" ]]; then
    "$EDITOR" --headless --path "$HERE" --import >/dev/null 2>&1 || true
fi
status=0
run() { # name, expect (pass|fail), engine args... [-- user args]
    local name="$1" expect="$2"
    shift 2
    echo "== $name (must $expect)"
    local log result=fail
    log="$(mktemp)"
    timeout 600 "$EDITOR" --path "$HERE" --fixed-fps 60 "$@" >"$log" 2>&1 || true
    grep -E "^AEH (FAIL|DONE|PASS)" "$log" || true
    grep -q "^AEH DONE failures=0$" "$log" && result=pass
    if [[ "$result" != "$expect" ]] || ! grep -q "^AEH DONE" "$log"; then
        status=1
        echo "-- $name: expected $expect, got $result"
        grep -vE "^AEH" "$log" | head -10
    fi
    rm -f "$log"
}
run forward_plus pass --rendering-driver vulkan --rendering-method forward_plus
run compatibility pass --rendering-driver opengl3 --rendering-method gl_compatibility
run control_average fail --rendering-driver vulkan --rendering-method forward_plus -- --mode=average
exit $status
