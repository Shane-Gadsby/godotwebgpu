#!/usr/bin/env bash
# The reflection atlas of Forward+ and Mobile grows with the probes (task 1148): the texture memory at 1, 3 and 9
# probes, and every ball's picture staying exactly the same through each growth, frame by frame.
# Usage: webgpu_tests/reflection_atlas_growth/run.sh [editor binary]; run_web.mjs does the same on WebGPU.
# OUT=<dir> keeps the pictures.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
source "$here/../lib/silent.sh"
bin="${1:-$here/../../bin/godot.linuxbsd.editor.x86_64}"
bin="$(realpath "$bin")"
tmp="$(mktemp -d)"
trap 'rm -r "$tmp"' EXIT
out="$(realpath -m "${OUT:-$tmp/shots}")"
mkdir -p "$out"
cp -r "$here/project" "$tmp/project"
export XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" XDG_CACHE_HOME="$tmp/cache"
status=0
godot() { # <method> <log name> <arguments to the project>
	local method="$1" log="$tmp/$1_$2.log"
	shift 2
	timeout 300 xvfb-run -a -s "-screen 0 1920x1080x24" "$bin" --path "$tmp/project" --rendering-method "$method" \
		--audio-driver Dummy -- "$@" >"$log" 2>&1 || status=1
	grep -E "^RAGROW|^Vulkan" "$log" || true
	grep -q "^RAGROW done, 0 failed" "$log" || status=1
	if grep -E -A3 "^(SCRIPT )?ERROR:" "$log" | head -12 | grep .; then
		echo "FAIL: errors in the run"
		status=1
	fi
}
for method in forward_plus mobile; do
	echo "== $method, one probe at a time"
	godot "$method" one "$out/$method.png"
	# The atlas grows while a probe is half way through its filtering, or after it: the same picture.
	echo "== $method, growth while a probe is filtered"
	godot "$method" during "$out/${method}_during.png" mixed 2
	echo "== $method, growth after it"
	godot "$method" after "$out/${method}_after.png" mixed 60
	if cmp -s "$out/${method}_during.png" "$out/${method}_after.png"; then
		echo "PASS: the same picture"
	else
		echo "FAIL: growth during filtering changed the picture"
		status=1
	fi
done
exit $status
