#!/usr/bin/env bash
# A Control hosted in a <godot-slot> draws over the page whatever its child index (board task 209), and a positioned
# child of a plain relative parent is painted over it. Pixel check in a window under Xvfb (Vulkan), ~10 s.
# Usage: run.sh [godot binary]   (default bin/godot.linuxbsd.editor.x86_64 of this checkout)
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp "$HERE/main.gd" "$WORK/"
printf 'config_version=5\n[application]\nconfig/name="slot_draw_order"\n[display]\nwindow/size/viewport_width=400\nwindow/size/viewport_height=200\n[rendering]\nrenderer/rendering_method="forward_plus"\n' > "$WORK/project.godot"
timeout 120 xvfb-run -a -s "-screen 0 800x600x24" "$GODOT" --path "$WORK" --rendering-driver vulkan --audio-driver Dummy -s main.gd > "$WORK/log" 2>&1
rc=$?
grep -E '^RESULT|SCRIPT ERROR' "$WORK/log"
if [[ $rc -ne 0 ]]; then
	echo "FAIL (exit $rc)"
	exit 1
fi
echo "PASS"
