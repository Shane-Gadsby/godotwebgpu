#!/usr/bin/env bash
# A material and its shader freed while a thread waits for that mesh's pipelines do not crash (it used to: the thread went
# on to the freed shader's pipelines, and a shader was freed under a compile). Needs a real Vulkan card, under a minute.
#   usage: free_while_loading.sh        env: EDITOR (godot binary, default bin/godot.linuxbsd.editor.x86_64)
set -u
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE=$(cd "$(dirname "$0")" && pwd)
EDITOR=${EDITOR:-$HERE/../../bin/godot.linuxbsd.editor.x86_64}
STATE=$(mktemp -d)
trap 'rm -r "$STATE"' EXIT
cp -r "$HERE/free_while_loading" "$STATE/project"
mkdir -p "$STATE/glcache"
export XDG_DATA_HOME="$STATE/data" XDG_CONFIG_HOME="$STATE/config" XDG_CACHE_HOME="$STATE/cache"
__GL_SHADER_DISK_CACHE_PATH="$STATE/glcache" xvfb-run -a -s "-screen 0 1280x720x24" \
	timeout -s KILL 240 "$EDITOR" --path "$STATE/project" --script res://main.gd >"$STATE/log" 2>&1
status=$?
if [ $status = 0 ] && grep -q "^FREEWHILELOADING done" "$STATE/log" && ! grep -q "SCRIPT ERROR" "$STATE/log"; then
	grep -E "^Vulkan|^FREEWHILELOADING" "$STATE/log"
	echo PASS
else
	echo "FAIL: exit $status"
	grep -E "^Vulkan|ERROR|system_error|what\(\)|handle_crash|FREEWHILE" "$STATE/log" | head -20
	exit 1
fi
