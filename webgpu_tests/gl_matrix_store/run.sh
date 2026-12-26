#!/usr/bin/env bash
# User shaders that write a component of a matrix and then store it whole, in the Compatibility renderer, natively (tasks
# 1023, 1030): spatial and canvas item shaders, with sky and fog shaders as controls. On the NVIDIA GPU where there is one,
# whose compiler lost such writes; GL_MATRIX_STORE_SOFTWARE=1 keeps the default GL (llvmpipe under xvfb), which never did.
# Particle shaders have their cases in ../gl_particle_features (sub2d_start, sub2d_twice). ~20 s.
#
#   webgpu_tests/gl_matrix_store/run.sh [editor binary]
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
EDITOR="${1:-${GODOT_EDITOR_BIN:-$REPO/bin/godot.linuxbsd.editor.x86_64}}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
if [[ -z "${GL_MATRIX_STORE_SOFTWARE:-}" ]] && command -v nvidia-smi >/dev/null; then
	export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
fi
# Always a hidden display of its own.
if [[ -z "${GL_MATRIX_STORE_XVFB:-}" ]]; then
	export GL_MATRIX_STORE_XVFB=1
	exec xvfb-run -a -s "-screen 0 1280x720x24" "$0" "$@"
fi
work="$(mktemp -d)"
cp -r "$HERE/project" "$work/project"
mkdir -p "$work/config" "$work/data" "$work/cache"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
# The driver's own shader cache would otherwise hand back an earlier build's programs.
export __GL_SHADER_DISK_CACHE=0
timeout 120 "$EDITOR" --path "$work/project" --audio-driver Dummy --rendering-method gl_compatibility --rendering-driver opengl3 >"$work/log" 2>&1
status=$?
grep -E "^MATRIX|OpenGL API|SHADER ERROR" "$work/log"
if ! grep -q "^MATRIX done" "$work/log"; then
	echo "the run did not finish (status $status); log: $work/log" >&2
	tail -20 "$work/log" >&2
	exit 1
fi
echo "log: $work/log"
exit $status
