#!/usr/bin/env bash
# Transparency, additive blending and highlights match Forward+ where the Compatibility renderer runs a post pass (task
# 861), and everywhere with rendering/gl_compatibility/linear_blending (task 1037).
# Usage: webgpu_tests/gl_linear_blend/run.sh [editor binary] [webgl template zip]
# It draws the variants with Forward+ (native Vulkan) first, then with the Compatibility renderer without and with the
# setting, which is judged against them. With a WebGL 2 template the setting is also checked in a web export in Chrome on
# the card. OUT=<dir> keeps the pictures.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
bin="${1:-$here/../../bin/godot.linuxbsd.editor.x86_64}"
bin="$(realpath "$bin")"
template="${2:-}"
tmp="$(mktemp -d)"
trap 'rm -r "$tmp"' EXIT
out="$(realpath -m "${OUT:-$tmp/shots}")"
mkdir -p "$out/forward_plus" "$out/gl_compatibility" "$out/linear_blending"
cp -r "$here/project" "$tmp/project"
cp -r "$here/project" "$tmp/project_linear"
printf '\n[rendering]\n\ngl_compatibility/linear_blending=true\n' >>"$tmp/project_linear/project.godot"
run=()
if [ -z "${GL_LINEAR_BLEND_NO_XVFB:-}" ]; then
	run=(xvfb-run -a -s "-screen 0 1920x1080x24")
fi
export XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" XDG_CACHE_HOME="$tmp/cache"
draw() { # <project> <method> <driver> <args...>
	local project="$1" method="$2" driver="$3"
	shift 3
	"${run[@]}" "$bin" --path "$tmp/$project" --rendering-method "$method" --rendering-driver "$driver" --audio-driver Dummy -- "$@"
}
draw project forward_plus vulkan "$out/forward_plus"
# The real card under Xvfb, where there is an NVIDIA one; llvmpipe otherwise.
if command -v nvidia-smi >/dev/null; then
	export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
fi
status=0
draw project gl_compatibility opengl3 "$out/gl_compatibility" "$out/forward_plus" || status=1
draw project_linear gl_compatibility opengl3 "$out/linear_blending" "$out/forward_plus" || status=1
if [ -n "$template" ]; then
	mkdir -p "$out/web"
	PROJECT_DIR="$tmp/project_linear" "$here/../gl_perf/export.sh" "$template" "$tmp/export" "$bin"
	"${run[@]}" node "$here/web.mjs" --dir "$tmp/export/site" --shots "$out/web" || status=1
	"$bin" --headless --path "$tmp/project_linear" -- "$out/web" "$out/forward_plus" judge || status=1
fi
exit $status
