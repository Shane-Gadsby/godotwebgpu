#!/usr/bin/env bash
# DirAccess.change_dir() no longer moves the whole process's working directory (upstream godotengine/godot#117872, issue
# #115321, board). DirAccessUnix::change_dir() chdir()ed into the target and back to test it, so any other thread's relative
# path (FileAccess.file_exists("project.godot")) or a DirAccess created at that moment (which starts at getcwd()) saw the
# wrong directory. Two threads open and change directories 3000 times while two read; before the fix both counters ran to
# the dozens in a second. Passes on both at 0, three runs. Headless, no GPU, about 10 s.
# Usage: run.sh [godot binary]   (default bin/godot.linuxbsd.editor.x86_64)
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp "$HERE/main.gd" "$WORK/"
printf 'config_version=5\n[application]\nconfig/name="dir_access_cwd"\n' > "$WORK/project.godot"
fail=0
for run in 1 2 3; do
	timeout 120 "$GODOT" --headless --path "$WORK" -s main.gd > "$WORK/log" 2>&1
	rc=$?
	result="$(sed -n 's/^RESULT \(.*\)$/\1/p' "$WORK/log")"
	if [[ $rc == 0 && "$result" == "0 0" ]]; then
		echo "PASS run $run: relative misses / wrong start dirs $result"
	else
		echo "FAIL run $run: exit $rc, relative misses / wrong start dirs ${result:-none}"
		fail=1
	fi
done
exit $fail
