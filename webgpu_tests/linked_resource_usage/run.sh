#!/usr/bin/env bash
# The editor's linked-resource accounting is lazy (upstream #122469, webgpu_notes/TASKS.md 4.132): a windowed editor under
# Xvfb (Vulkan, own display, nothing touches the desktop) runs plugin.gd in a scratch project.
#   shot / undo modes: the inspector's link icon for a mesh shared by two nodes, once the other user is removed, and
#     after undoing that removal; check.py compares the icon's pixels (needs Pillow).
#   perf mode: 5000 MeshInstance3D nodes, each with a built-in BoxMesh and one shared material, are added under the
#     edited scene and removed; prints the time to add and have the Scene dock populate them (spawn_total) and to clear
#     them (clear_all). Informational: the numbers vary 20% between runs. Before the change: ~700 and ~450 ms;
#     after: ~400 and ~250 ms (24 cores).
# Usage: run.sh [godot binary]   (default bin/godot.linuxbsd.editor.x86_64); about 1 minute.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/addons/bench"
cp "$HERE/plugin.gd" "$WORK/addons/bench/plugin.gd"
cp "$HERE/main.tscn" "$WORK/main.tscn"
printf '[plugin]\nname="bench"\ndescription="x"\nauthor="x"\nversion="1"\nscript="plugin.gd"\n' > "$WORK/addons/bench/plugin.cfg"
printf 'config_version=5\n[application]\nconfig/name="linked_resource_usage"\nrun/main_scene="res://main.tscn"\n[editor_plugins]\nenabled=PackedStringArray("res://addons/bench/plugin.cfg")\n' > "$WORK/project.godot"

editor() { # mode, output prefix
	BENCH_MODE="$1" BENCH_OUT="$WORK/$2" timeout 150 xvfb-run -a -s "-screen 0 1920x1080x24" \
		"$GODOT" --editor --path "$WORK" --resolution 1600x900 2>&1
}
fail=0
editor shot shot | grep -E "SCRIPT ERROR|Parse Error" && fail=1
editor undo undo | grep -E "SCRIPT ERROR|Parse Error" && fail=1
python3 -I "$HERE/check.py" "$WORK" || fail=1
editor perf perf | grep -A6 RESULT
exit $fail
