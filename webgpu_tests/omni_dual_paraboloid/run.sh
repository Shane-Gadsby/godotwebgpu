#!/usr/bin/env bash
# Dual paraboloid omni shadows in the Compatibility renderer (task 867): the shadow must be there, without an error, and match the one
# native Vulkan draws (Forward+ makes the reference; Mobile and Compatibility are compared with it).
#
#   run.sh [--binary <godot>] [--web <web template zip>] [--out <dir>]
#
# --web also exports the project with a WebGL 2 template and runs it in system Chrome. Needs the real card.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
web=""
out=""
while [ $# -gt 0 ]; do
	case "$1" in
	--binary) shift; binary="$1" ;;
	--web) shift; web="$(realpath "$1")" ;;
	--out) shift; out="$1" ;;
	*) echo "unknown option $1" >&2; exit 64 ;;
	esac
	shift
done
[ -n "$out" ] || out="$(mktemp -d)"
mkdir -p "$out"
out="$(realpath "$out")"
project="$out/project"
rm -rf "$project"
cp -r "$here/project" "$project"
export XDG_CONFIG_HOME="$out/config" XDG_DATA_HOME="$out/data" XDG_CACHE_HOME="$out/cache"
# A Compatibility run on a PRIME machine draws on llvmpipe unless it asks for the card.
command -v nvidia-smi >/dev/null && export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
failed=0
for renderer in forward_plus mobile gl_compatibility; do
	driver=vulkan
	[ "$renderer" = gl_compatibility ] && driver=opengl3
	args=(--out="$out/$renderer")
	[ "$renderer" != forward_plus ] && args+=(--reference="$out/forward_plus/mask.png")
	mkdir -p "$out/$renderer"
	log="$out/$renderer/log.txt"
	xvfb-run -a -s "-screen 0 1280x720x24" "$binary" --path "$project" --audio-driver Dummy --rendering-method "$renderer" \
			--rendering-driver "$driver" -- "${args[@]}" >"$log" 2>&1 || true
	echo "== $renderer"
	grep -E "^(shadowed|RESULT|ERROR|WARNING)|Using Device" "$log" | sort | uniq -c
	grep -q "^RESULT PASS" "$log" || failed=1
	if grep -q "^ERROR" "$log"; then
		echo "errors in $log"
		failed=1
	fi
done
if [ -n "$web" ]; then
	echo "== web (WebGL 2)"
	xvfb-run -a -s "-screen 0 1280x720x24" node "$here/run_web.mjs" --editor "$binary" --template "$web" --project "$project" --reference "$out/forward_plus/mask.png" --out "$out/web" || failed=1
fi
exit $failed
