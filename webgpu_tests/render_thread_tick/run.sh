#!/usr/bin/env bash
# RenderingServer tick() and pre_draw() run on the render thread under the Separate thread model (upstream
# godotengine/godot#125355, webgpu_notes/TASKS.md 4.131). Native Vulkan Forward+ in a window under Xvfb: 300 frames of a
# 400-instance MultiMesh with physics interpolation (high quality), moved every physics tick. Before the fix every frame
# logged "This function (buffer_update) can only be called from the render thread" (299 in this run) and raced the
# render thread's reads. Passes on zero such errors after at least 250 frames.
# The exit code is not checked: every Separate-model quit aborts in RenderingDevice::finalize(), stock 4.8 too (board).
# Usage: run.sh [godot binary]   (default bin/godot.linuxbsd.editor.x86_64); about 15 s.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp "$HERE/main.gd" "$WORK/"
printf 'config_version=5\n[application]\nconfig/name="render_thread_tick"\n[display]\nwindow/size/viewport_width=640\nwindow/size/viewport_height=360\n[physics]\ncommon/physics_interpolation=true\ncommon/physics_ticks_per_second=30\n[rendering]\nrenderer/rendering_method="forward_plus"\ndriver/threads/thread_model=2\n' > "$WORK/project.godot"

timeout 120 xvfb-run -a -s "-screen 0 1920x1080x24" "$GODOT" --path "$WORK" --rendering-driver vulkan --audio-driver Dummy \
	-s main.gd > "$WORK/log" 2>&1
frames="$(sed -n 's/^FRAMES \([0-9]*\)$/\1/p' "$WORK/log")"
errors="$(grep -c 'buffer_update) can only be called from the render thread' "$WORK/log")"
if [[ "${frames:-0}" -ge 250 && "$errors" == 0 ]] && ! grep -q 'SCRIPT ERROR' "$WORK/log"; then
	echo "RESULT: PASS ($frames frames, no off-thread buffer_update)"
	exit 0
fi
echo "RESULT: FAIL (${frames:-no} frames, $errors off-thread buffer_update errors)"
grep -m3 'ERROR' "$WORK/log"
exit 1
