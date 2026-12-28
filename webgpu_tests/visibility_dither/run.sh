#!/usr/bin/env bash
# The dithered visibility range fade of Forward+ (task 1153): two objects cross-fading cover every pixel once, a
# dithered object stays in the opaque passes (screen texture, normal buffer) with its shadow whole, and the alpha fade
# still blends. With and without the depth pre-pass. run_web.mjs does the same on WebGPU.
# Usage: webgpu_tests/visibility_dither/run.sh [editor binary]
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
source "$here/../lib/silent.sh"
bin="${1:-$here/../../bin/godot.linuxbsd.editor.x86_64}"
bin="$(realpath "$bin")"
tmp="$(mktemp -d)"
trap 'rm -r "$tmp"' EXIT
cp -r "$here/project" "$tmp/project"
export XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" XDG_CACHE_HOME="$tmp/cache"
status=0
for prepass in true false; do
	log="$tmp/$prepass.log"
	echo "== depth pre-pass $prepass"
	printf '[rendering]\n\ndriver/depth_prepass/enable=%s\n' "$prepass" >"$tmp/project/override.cfg"
	timeout 300 xvfb-run -a -s "-screen 0 1920x1080x24" "$bin" --path "$tmp/project" --rendering-method forward_plus \
		--audio-driver Dummy >"$log" 2>&1 || status=1
	grep -E "^VDITHER|^Vulkan" "$log" || true
	grep -q "^VDITHER done, 0 failed" "$log" || status=1
	if grep -E -A3 "^(SCRIPT )?ERROR:|SHADER ERROR" "$log" | head -12 | grep .; then
		echo "FAIL: errors in the run"
		status=1
	fi
done
exit $status
