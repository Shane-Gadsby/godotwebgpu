#!/usr/bin/env bash
# Auto exposure must not amplify the sky's debanding noise into a grey hatched field, natively, on Forward+ (the
# only renderer with auto exposure): see sky_noise.gd. Needs a display and a real renderer; --headless has none (run
# it under xvfb-run -a -s "-screen 0 1280x720x24" off the user's display).
#
#   ./run.sh [editor binary] [out dir]          ONLY=black_moon,dim_gradient,no_debanding,manual_dither narrows it
#                                               METHODS=mobile adds nothing: it has no auto exposure
#
# Exit 0 when every case passes.
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}}"
OUT="${2:-$HERE/out}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR"; exit 1; }
[[ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]] || { echo "needs a display (or run under xvfb-run)"; exit 1; }
if [[ ! -d "$HERE/.godot" ]]; then
    "$EDITOR" --headless --path "$HERE" --import >/dev/null 2>&1 || true
fi
status=0
for method in ${METHODS:-forward_plus}; do
    echo "== $method"
    log="$(mktemp)"
    "$EDITOR" --path "$HERE" --rendering-driver vulkan --rendering-method "$method" --resolution 640x360 \
        -- --out="$OUT/$method" ${ONLY:+--only="$ONLY"} >"$log" 2>&1 || true
    grep -E "^SKYNOISE|Forward|Mobile" "$log" || true
    grep -q "^SKYNOISE DONE failures=0" "$log" || status=1
    rm -f "$log"
done
exit $status
