#!/usr/bin/env bash
# A file that comes back at a path the editor knew keeps its UID and import settings (board task 475): deleted and
# replaced while the editor runs, between two sessions, or with only its .import lost; a moved file takes its UID along;
# and when a UID really changes, the editor offers to update the files naming the old one (a windowed editor under Xvfb, skipped
# without xvfb-run; SHOTS=<dir> keeps a picture of the question). ~15 s. EDITOR_BIN overrides the editor.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf -- "$WORK"' EXIT
cp -r "$(dirname "$0")/project" "$WORK/project"
export XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" XDG_CACHE_HOME="$WORK/cache"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME"
run() { PHASE="$1" timeout 120 "$EDITOR" --headless --editor --path "$WORK/project" > "$WORK/$1.log" 2>&1; }
status=0
if command -v xvfb-run > /dev/null; then
	cp -r "$(dirname "$0")/project" "$WORK/changed"
	(
		export XDG_CONFIG_HOME="$WORK/config2" XDG_DATA_HOME="$WORK/data2" XDG_CACHE_HOME="$WORK/cache2" PHASE=changed
		mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME"
		timeout 120 xvfb-run -a -s "-screen 0 1600x1000x24" "$EDITOR" --editor --path "$WORK/changed" --resolution 1600x1000 --position 0,0 --rendering-driver opengl3 --audio-driver Dummy > "$WORK/changed.log" 2>&1
	) &
	changed=$!
else
	echo "SKIP the question about a changed UID: no xvfb-run" | tee "$WORK/changed.log"
	changed=
fi
run open || status=1
[[ "$status" == 0 || -f "$WORK/project/expected.txt" ]] || { tail -30 "$WORK/open.log"; exit 1; }
cd "$WORK/project"
rm -f closed.svg.import closed.gd.uid lost.svg lost.svg.import
printf '<svg xmlns="http://www.w3.org/2000/svg" width="4" height="4"/>' > closed.svg
printf 'extends Node2D\n' > closed.gd
run closed || status=1
[[ -z "$changed" ]] || wait "$changed" || status=1
grep -hE "\[UID-KEEP\]" "$WORK/open.log" "$WORK/closed.log" "$WORK/changed.log" || true
exit "$status"
