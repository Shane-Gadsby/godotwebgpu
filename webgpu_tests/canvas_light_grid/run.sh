#!/usr/bin/env bash
# The RenderingDevice 2D renderer (Forward+ and Mobile) tests an item against the lights near it, not all of them (task 949).
# Runs ./project natively on a hidden display with `--verbose` and reads the renderer's "Canvas (RD) stats" line (~20 s).
#   webgpu_tests/canvas_light_grid/run.sh [editor binary] [work dir]
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${1:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}"
W="${2:-$(mktemp -d)}"
mkdir -p "$W/xdg"
rm -rf "$W/project"
cp -r "$HERE/project" "$W/project"
export XDG_CONFIG_HOME="$W/xdg/config" XDG_DATA_HOME="$W/xdg/data" XDG_CACHE_HOME="$W/xdg/cache"

# 500 items under 64 lights: testing every light would be 32,000 tests.
LIMIT=4000
fail=0
for run in forward_plus mobile "forward_plus tiled" "mobile tiled"; do
	read -r method tiled <<<"$run"
	name="$method${tiled:+_$tiled}"
	log="$W/$name.log"
	xvfb-run -a -s "-screen 0 1280x720x24" timeout 120 "$GODOT" --path "$W/project" --rendering-method "$method" \
		--audio-driver Dummy --verbose -- items=500 lights=64 $tiled "shot=$W/$name.png" >"$log" 2>&1
	value="$(grep "Canvas (RD) stats" "$log" | grep -o "light_tests=[0-9]*" | cut -d= -f2 | sort -n | tail -1)"
	if [[ -n "$value" && "$value" -le "$LIMIT" && -s "$W/$name.png" ]]; then
		echo "PASS $name light_tests=$value (limit $LIMIT)"
	else
		echo "FAIL $name light_tests=${value:-not printed} (limit $LIMIT), log $log"
		fail=1
	fi
	grep -E "^(SCRIPT )?ERROR" "$log" | head -5
	grep -qE "^(SCRIPT )?ERROR" "$log" && fail=1
done
exit $fail
