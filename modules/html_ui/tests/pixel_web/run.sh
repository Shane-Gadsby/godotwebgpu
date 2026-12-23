#!/usr/bin/env bash
# Web pixel run (task 619): the filter, shadow and gradient subset of the pixel harness (fixtures.txt) exported to the web, shown in headed Chrome
# under Xvfb on the real card, and compared with the Chrome shots of the same pages (tests/pixel/compare.py) with the numbers of tolerances.json
# plus tolerances_web_<renderer>.json. WebGPU is the project's Forward+ in the browser; WebGL 2 is Compatibility.
#
#   run.sh [--template <web template zip>] [--renderer webgpu|webgl] [--no-chrome] [fixture ...]
#
# --template   default bin/godot.web.template_release.wasm32.nothreads.dlink.zip (webgpu) or ....dlink.webgl.zip (webgl) of this worktree; build them with
#              the lines of CLAUDE.md (scons platform=web target=template_release dlink_enabled=yes threads=no, with webgpu=yes opengl3=no, or
#              webgpu=no opengl3=yes for WebGL 2) through bq
# --no-chrome  reuse the Chrome shots in tests/pixel/results/chrome
# MUTATE=1 judges each shot against the Chrome shot of the next fixture instead: the comparison must fail for every one (it proves the check can).
# Run `pb proc browser-gpu` first: Chrome is headed (a headless one has no real WebGPU adapter), with --use-angle=vulkan for WebGL 2.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../../../.." && pwd)"
renderer=webgpu
template=""
chrome=1
fixtures=()
while [ $# -gt 0 ]; do
	case "$1" in
	--template) shift; template="$1" ;;
	--renderer) shift; renderer="$1" ;;
	--no-chrome) chrome=0 ;;
	--*) echo "unknown option $1" >&2; exit 64 ;;
	*) fixtures+=("${1%.html}") ;;
	esac
	shift
done
if [ -z "$template" ]; then
	template="$repo/bin/godot.web.template_release.wasm32.nothreads.dlink.zip"
	[ "$renderer" = webgl ] && template="$repo/bin/godot.web.template_release.wasm32.nothreads.dlink.webgl.zip"
fi
[ -f "$template" ] || { echo "no web template at $template" >&2; exit 66; }
names=("${fixtures[@]}")
if [ ${#names[@]} -eq 0 ]; then
	mapfile -t names < <(grep -v '^#' "$here/fixtures.txt" | grep -v '^$')
fi
if [ "$chrome" = 1 ]; then
	node "$here/../pixel/chrome_shot.mjs" "${names[@]}"
fi
out="$here/../pixel/results/web-$renderer"
rm -f "$out"/*.png 2>/dev/null || true
xvfb-run -a -s "-screen 0 1280x720x24" node "$here/run.mjs" --template "$template" --renderer "$renderer" "${fixtures[@]}"
if [ -n "${MUTATE:-}" ]; then
	wrong="$(mktemp -d)"
	trap 'rm -rf "$wrong"' EXIT
	for i in "${!names[@]}"; do
		cp "$here/../pixel/results/chrome/${names[$(( (i + 1) % ${#names[@]} ))]}.png" "$wrong/${names[$i]}.png"
	done
	if python3 "$here/../pixel/compare.py" --chrome "$wrong" --godot "$out" --diff "$out-diff" --renderer "web_$renderer" "${names[@]}" | grep -q "^PASS"; then
		echo "MUTATE: a shot passed against the wrong picture: the comparison cannot fail" >&2
		exit 1
	fi
	echo "MUTATE: every shot fails against the wrong picture, as it must"
	exit 0
fi
python3 "$here/../pixel/compare.py" --godot "$out" --diff "$out-diff" --renderer "web_$renderer" "${names[@]}"
