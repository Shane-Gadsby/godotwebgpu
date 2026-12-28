#!/usr/bin/env bash
# The silhouette of an in-focus object with depth of field on and off, natively, on Forward+ (compute effects) and
# Forward Mobile (raster effects): see dof_edges.gd. Needs a display and a real renderer; --headless has none.
#
#   ./run.sh [editor binary] [out dir]
#
# Exit 0 when depth of field leaves every edge alone.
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
for method in forward_plus mobile; do
	echo "== $method"
	log="$(mktemp)"
	"$EDITOR" --path "$HERE" --rendering-driver vulkan --rendering-method "$method" --resolution 640x360 \
		-- --out="$OUT/$method" >"$log" 2>&1 || true
	grep -E "^DOFEDGE|Forward|Mobile|ERROR" "$log" || true
	grep -q "^DOFEDGE DONE failures=0" "$log" || status=1
	rm -f "$log"
done
exit $status
