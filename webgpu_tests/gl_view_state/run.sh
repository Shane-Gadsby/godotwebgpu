#!/usr/bin/env bash
# Compatibility renderer, task 869: several views of one world. A light left out of one view's buffers must not take another
# view's place in them, a probe without shadows must not sample the last view's, and a decal faded out of one view must stay
# out of it. Pixels against Forward+ (rendered by the same binary), draw calls per view.
#
#   run.sh [--binary <godot>] [--web <web_webgl template zip>] [--out <dir>]
#
# --web also exports the project with a WebGL 2 template and runs it in system Chrome (PLAYWRIGHT_DIR=<node_modules> when
# the worktree has none).
# Needs the real card, under Xvfb, about a minute.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../.." && pwd)"
binary="$repo/bin/godot.linuxbsd.editor.x86_64"
out=""
web=""
while [ $# -gt 0 ]; do
	case "$1" in
	--binary) shift; binary="$1" ;;
	--out) shift; out="$1" ;;
	--web) shift; web="$(realpath "$1")" ;;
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
failed=0
"$binary" --headless --path "$project" --import >"$out/import.log" 2>&1 || true
# run <name> <log> <args...>
run() {
	local log="$out/$1.log"
	echo "== $1"
	shift
	xvfb-run -a -s "-screen 0 1280x720x24" "$binary" --path "$project" --audio-driver Dummy "$@" >"$log" 2>&1 || true
	grep -E "^(check|reference|RESULT|ERROR|WARNING|SCRIPT ERROR)|Using Device" "$log" || true
	grep -q "^RESULT PASS" "$log" || failed=1
	if grep -qE "^(SCRIPT )?ERROR" "$log"; then
		echo "errors in $log"
		failed=1
	fi
}
run forward_plus --rendering-method forward_plus --rendering-driver vulkan -- --write "--ref=$project/ref.json"
# A Compatibility run on a PRIME machine draws on llvmpipe unless it asks for the card.
if command -v nvidia-smi >/dev/null; then
	export __GLX_VENDOR_LIBRARY_NAME=nvidia __NV_PRIME_RENDER_OFFLOAD=1
fi
run compatibility --rendering-method gl_compatibility --rendering-driver opengl3 -- "--ref=$project/ref.json"
if [ -n "$web" ]; then
	echo "== web (WebGL 2)"
	unset __GLX_VENDOR_LIBRARY_NAME __NV_PRIME_RENDER_OFFLOAD
	xvfb-run -a -s "-screen 0 1280x720x24" node "$here/../shadow_pass_cap/run_web.mjs" --editor "$binary" --template "$web" --project "$project" --out "$out/web" || failed=1
fi
exit $failed
