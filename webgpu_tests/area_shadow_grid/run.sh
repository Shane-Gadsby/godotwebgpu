#!/bin/bash
# The dot grid in an area light's soft shadow (task 1220). run.sh [editor] [out folder] [web template zip]; pictures stay in
# the out folder. With a WebGPU template it also runs in headed system Chrome on the card.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
EDITOR="${1:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
OUT="${2:-$(mktemp -d)}"
export XDG_CONFIG_HOME="$OUT/config" XDG_DATA_HOME="$OUT/data" XDG_CACHE_HOME="$OUT/cache"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME"
status=0
for method in forward_plus mobile; do
	echo "== $method"
	timeout 120 xvfb-run -a -s "-screen 0 1920x1080x24" "$EDITOR" --rendering-driver vulkan --rendering-method "$method" \
		--path "$HERE/project" -- --out="$OUT" --tag="$method" 2>&1 | grep -E "^(PASS|FAIL|DONE)|ERROR" | tee "$OUT/$method.log" || true
	grep -q "DONE failures=0" "$OUT/$method.log" || status=1
done
if [ -n "${3:-}" ]; then
	echo "== web (WebGPU, Forward+)"
	cp -r "$HERE/project" "$OUT/web_project"
	mkdir -p "$OUT/web"
	xvfb-run -a -s "-screen 0 1920x1080x24" node "$HERE/run_web.mjs" --editor "$(realpath "$EDITOR")" --template "$(realpath "$3")" \
		--project "$OUT/web_project" --out "$OUT/web" || status=1
fi
echo "pictures: $OUT"
exit $status
