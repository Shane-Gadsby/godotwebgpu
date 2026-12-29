#!/usr/bin/env bash
# The silhouette of an in-focus object with depth of field on and off, natively, on Forward+ (compute effects),
# Forward Mobile (raster effects) and Compatibility (OpenGL): see dof_edges.gd. Needs a display and a real renderer;
# --headless has none. METHODS="gl_compatibility" narrows it.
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
for method in ${METHODS:-forward_plus mobile gl_compatibility}; do
	echo "== $method"
	log="$(mktemp)"
	driver=vulkan
	gl_env=()
	if [[ "$method" == gl_compatibility ]]; then
		driver=opengl3
		# The GPU, not llvmpipe, where there is an NVIDIA one. GL_CARD=0 keeps the software renderer.
		if [[ "${GL_CARD:-1}" == 1 ]] && command -v nvidia-smi >/dev/null; then
			gl_env=(__GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1)
		fi
	fi
	env "${gl_env[@]}" "$EDITOR" --path "$HERE" --rendering-driver "$driver" --rendering-method "$method" --resolution 640x360 \
		-- --out="$OUT/$method" >"$log" 2>&1 || true
	grep -E "^DOFEDGE|Forward|Mobile|ERROR" "$log" || true
	grep -q "^DOFEDGE DONE failures=0" "$log" || status=1
	rm -f "$log"
done
exit $status
