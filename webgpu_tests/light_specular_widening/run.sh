#!/usr/bin/env bash
# LIGHT_SPECULAR_ALPHA_WIDENING in a spatial shader's light(), in Forward+, Mobile and Compatibility (hidden display).
set -euo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
EDITOR="${GODOT_EDITOR_BIN:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
HOME_DIR="$(mktemp -d)"
trap 'rm -rf "$HOME_DIR"' EXIT
export XDG_CONFIG_HOME="$HOME_DIR/config" XDG_DATA_HOME="$HOME_DIR/data" XDG_CACHE_HOME="$HOME_DIR/cache"
status=0
for method in forward_plus mobile gl_compatibility; do
    echo "== $method"
    out="$(xvfb-run -a -s "-screen 0 1920x1080x24" "$EDITOR" --path "$HERE" --rendering-method "$method" --resolution 256x256 -s check.gd 2>&1)" || status=1
    grep -E "Vulkan|OpenGL|^(PASS|FAIL|DONE)|ERROR" <<<"$out" || true
    grep -q "DONE failures=0" <<<"$out" || status=1
done
exit $status
