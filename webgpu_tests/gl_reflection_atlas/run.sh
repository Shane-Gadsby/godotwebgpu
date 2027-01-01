#!/usr/bin/env bash
# The reflection atlas of the Compatibility renderer takes memory for the probes there are, not for all its places
# (task 886). Usage: webgpu_tests/gl_reflection_atlas/run.sh [editor binary]; run_web.mjs does the same in a browser.
# Each run also checks that every ball reflects the walls of its own room. OUT=<dir> keeps the pictures.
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
run=()
if [ -z "${GL_REFLECTION_ATLAS_NO_XVFB:-}" ]; then
	run=(xvfb-run -a -s "-screen 0 1920x1080x24")
fi
export XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" XDG_CACHE_HOME="$tmp/cache"
# The real card under Xvfb, where there is an NVIDIA one; llvmpipe otherwise.
if command -v nvidia-smi >/dev/null; then
	export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
fi
status=0
check() { # <probes> <mode> <places in the atlas> <most bytes the probes may add> [faces a frame]
	local probes="$1" mode="$2" places="$3" limit="$4" faces="${5:-6}" log="$tmp/$1_$2_${5:-6}.log" mem
	printf '[rendering]\n\nreflections/reflection_atlas/reflection_count=%d\ngl_compatibility/reflection_probes/faces_per_frame=%d\n' \
		"$places" "$faces" >"$tmp/project/override.cfg"
	echo "== $probes probes, $mode, $faces faces a frame"
	timeout 180 "${run[@]}" "$bin" --path "$tmp/project" --rendering-method gl_compatibility --rendering-driver opengl3 --audio-driver Dummy \
		-- "$probes" "$mode" "$out/${probes}_${mode}_$faces.png" >"$log" 2>&1 || status=1
	grep -E "^RATLAS|OpenGL API" "$log" || true
	grep -q "^RATLAS done, 0 failed" "$log" || status=1
	if grep -E -A3 "^(SCRIPT )?ERROR:|^WARNING: Could not" "$log" | head -12 | grep .; then
		echo "FAIL: errors in the run"
		status=1
	fi
	mem="$(sed -n 's/^RATLAS probes=.* mem=\([0-9]*\)$/\1/p' "$log")"
	if [ -z "$mem" ] || [ "$mem" -gt "$limit" ]; then
		echo "FAIL: the probes added ${mem:-an unknown number of} bytes of texture memory, more than $limit"
		status=1
	else
		echo "PASS: $mem bytes of texture memory, at most $limit"
	fi
}
# A probe's cube of 256 with its mipmaps is 2.1 MB and the capture's depth buffer 1.2 MB.
check 0 once 64 65536
check 1 once 64 8500000
check 4 once 64 15000000
check 16 once 64 41500000
check 4 mixed 64 17500000
# As on the web: the every-frame probes are all half way through their faces at once, each in its own cube.
check 4 mixed 64 17500000 1
check 2 full 1 8500000
exit $status
