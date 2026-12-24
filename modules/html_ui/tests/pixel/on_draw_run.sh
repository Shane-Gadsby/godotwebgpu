#!/usr/bin/env bash
# The on_draw check (task 641) on a real window under Xvfb, on the renderers the HTML UI is held to (a few seconds each). OUT=<dir> keeps the
# pictures.
#   on_draw_run.sh [--renderer forward_plus|mobile|gl_compatibility|all] [<godot editor binary>]
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
renderer=all
if [ "${1:-}" = "--renderer" ]; then renderer="$2"; shift 2; fi
binary="${1:-$(cd "$here/../../../.." && pwd)/bin/godot.linuxbsd.editor.x86_64}"
[ -x "$binary" ] || binary="$(cd "$here/../../../.." && pwd)/bin/godot.linuxbsd.editor.dev.x86_64"
[ "$renderer" = all ] && renderer="forward_plus mobile gl_compatibility"
status=0
for r in $renderer; do
	driver=vulkan
	[ "$r" = gl_compatibility ] && driver=opengl3
	log="$(mktemp)"
	echo "== $r"
	xvfb-run -a -s "-screen 0 800x600x24" timeout 120 "$binary" --path "$here" --rendering-driver "$driver" --rendering-method "$r" \
		-s res://on_draw_check.gd -- ${OUT:+$OUT/$r} >"$log" 2>&1
	code=$?
	grep -E "^ok|^FAIL|^on_draw_check|SCRIPT ERROR|^ERROR" "$log"
	[ $code -ne 0 ] && status=1
	rm -f "$log"
done
exit $status
