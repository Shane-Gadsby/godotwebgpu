#!/usr/bin/env bash
# An executable that is replaced while it runs (an editor installed over an open one) must still start itself: the Play button did
# nothing but say "Connection impossible to the game process." Linux only, headless, a few seconds.
#   tests/replaced_executable/run.sh [binary]
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
bin="$(realpath "${1:-$here/../../bin/godot.linuxbsd.editor.x86_64}")"
work="$(mktemp -d)"
trap 'rm -r "$work"' EXIT
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
mkdir "$work/project"
cp "$here/check.gd" "$here/project.godot" "$work/project/"
cp "$bin" "$work/godot"
timeout 60 "$work/godot" --headless --path "$work/project" -s check.gd -- "$work/go" > "$work/log" 2>&1 &
pid=$!
for _ in $(seq 300); do grep -q READY "$work/log" && break; sleep 0.1; done
cp "$bin" "$work/new"
mv -f "$work/new" "$work/godot"
[[ "$(readlink "/proc/$(pgrep -P "$pid" | head -1)/exe")" == *" (deleted)" ]] || { echo "FAIL: the executable was not replaced while it ran"; exit 1; }
touch "$work/go"
wait "$pid" || true
grep -E "^(PATH|CHILD)|child process" "$work/log" || true
if grep -qx "PATH $work/godot" "$work/log" && grep -qx "CHILD 7" "$work/log"; then
	echo "PASS"
else
	echo "FAIL"
	exit 1
fi
