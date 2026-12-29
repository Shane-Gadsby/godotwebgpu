#!/usr/bin/env bash
# A threaded load with sub-threads of a scene with many materials, while a window draws, finishes (it used to deadlock
# the worker pool), and so does one without sub-threads. Needs a real Vulkan card, about 4 minutes, cold caches.
#   usage: sub_threads_load.sh        env: EDITOR (godot binary, default bin/godot.linuxbsd.editor.x86_64)
set -u
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE=$(cd "$(dirname "$0")" && pwd)
EDITOR=${EDITOR:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}
STATE=$(mktemp -d)
trap 'rm -r "$STATE"' EXIT
cp -r "$HERE/sub_threads_load" "$STATE/project"
export XDG_DATA_HOME="$STATE/data" XDG_CONFIG_HOME="$STATE/config" XDG_CACHE_HOME="$STATE/cache"
timeout 120 "$EDITOR" --headless --path "$STATE/project" --script res://make.gd >"$STATE/make.log" 2>&1
[ -f "$STATE/project/level.scn" ] || { cat "$STATE/make.log"; echo "FAIL: the scene was not made"; exit 1; }
fail=0
for mode in --no-sub-threads --sub-threads; do
	rm -rf "$STATE/data" "$STATE/glcache"
	mkdir -p "$STATE/glcache"
	__GL_SHADER_DISK_CACHE_PATH="$STATE/glcache" xvfb-run -a -s "-screen 0 1280x720x24" \
		timeout -s KILL 240 "$EDITOR" --path "$STATE/project" -- $mode >"$STATE/log" 2>&1
	status=$?
	ms=$(sed -n 's/^SUBTHREADS loaded_ms=//p' "$STATE/log")
	if [ $status = 0 ] && [ -n "$ms" ]; then
		echo "ok   $mode: loaded in $ms ms"
	else
		echo "FAIL $mode: exit $status, ${ms:+loaded}${ms:-never loaded}"
		grep -E "^Vulkan|ERROR" "$STATE/log" | head
		fail=1
	fi
done
[ $fail = 0 ] && echo PASS
exit $fail
