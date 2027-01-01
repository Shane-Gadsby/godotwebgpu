#!/usr/bin/env bash
# The CPU work of 2D canvas commands in the Compatibility renderer (task 904). Runs ./project natively on a hidden display with
# `--verbose` and reads the renderer's "Canvas (GLES3) stats" line: canvas textures are looked up once for a batch, not for each
# command, and an item is tested against the lights near it, not all of them. Then draws it again with every command changing texture, which must give the same picture.
#   webgpu_tests/gl_canvas_cpu/run.sh [editor binary] [work dir]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${1:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
W="${2:-$(mktemp -d)}"
mkdir -p "$W/xdg"
rm -rf "$W/project"
cp -r "$HERE/project" "$W/project"
export XDG_CONFIG_HOME="$W/xdg/config" XDG_DATA_HOME="$W/xdg/data" XDG_CACHE_HOME="$W/xdg/cache"

run() { # <log> <args...>
	local log="$1"
	shift
	xvfb-run -a -s "-screen 0 1280x720x24" timeout 120 "$GODOT" --path "$W/project" --rendering-method gl_compatibility \
		--audio-driver Dummy --verbose -- "$@" >"$log" 2>&1
}
run "$W/runs.log" "shot=$W/runs.png"
run "$W/split.log" split "shot=$W/split.png"

fail=0
stat() { # <name>: the largest value printed
	grep "Canvas (GLES3) stats" "$W/runs.log" | grep -o "$1=[0-9]*" | cut -d= -f2 | sort -n | tail -1
}
check() { # <name> <limit>
	local value
	value="$(stat "$1")"
	if [[ -n "$value" && "$value" -le "$2" ]]; then
		echo "PASS $1=$value (limit $2)"
	else
		echo "FAIL $1=${value:-not printed} (limit $2)"
		fail=1
	fi
}
check texture_resolves 80
check light_tests 1000
check material_binds 4
check map_binds 30
if [[ -s "$W/runs.png" ]] && cmp -s "$W/runs.png" "$W/split.png"; then
	echo "PASS the same picture with a texture change at every command"
else
	echo "FAIL the pictures differ: $W/runs.png $W/split.png"
	fail=1
fi
grep -E "^(SCRIPT )?ERROR" "$W/runs.log" | head -5
grep -qE "^(SCRIPT )?ERROR" "$W/runs.log" && fail=1
exit $fail
