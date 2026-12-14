#!/usr/bin/env bash
# A normal quit exits 0 under every thread model (upstream godotengine/godot#124799, PR #123391, board task 170,
# TASKS.md). Native Vulkan Forward+ in a window under Xvfb: 30 frames, then quit. Under the Separate
# model (rendering/driver/threads/thread_model=2) the main RenderingDevice still recorded the render worker's thread id
# after the worker had exited, so the display server's destructor failed RenderingDevice::finalize()'s thread guard
# ("This function (finalize) can only be called from the render thread.") and the process aborted: exit 134 on every
# quit. Passes on exit 0 and no such error for the single-unsafe (0), Safe (1) and Separate (2) models.
# Usage: run.sh [godot binary]   (default bin/godot.linuxbsd.editor.x86_64); about 15 s.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp "$HERE/main.gd" "$WORK/"

fail=0
for model in 0 1 2; do
	printf 'config_version=5\n[application]\nconfig/name="render_thread_quit"\n[display]\nwindow/size/viewport_width=320\nwindow/size/viewport_height=180\n[rendering]\nrenderer/rendering_method="forward_plus"\ndriver/threads/thread_model=%s\n' "$model" > "$WORK/project.godot"
	log="$WORK/log_$model"
	timeout 120 xvfb-run -a -s "-screen 0 1920x1080x24" "$GODOT" --path "$WORK" --rendering-driver vulkan --audio-driver Dummy \
		-s main.gd > "$log" 2>&1
	rc=$?
	errors="$(grep -c 'can only be called from the render thread' "$log")"
	if [[ $rc == 0 && "$errors" == 0 ]]; then
		echo "PASS thread_model=$model: exit $rc, no render thread errors"
	else
		echo "FAIL thread_model=$model: exit $rc, $errors render thread errors"
		grep -m3 'ERROR' "$log"
		fail=1
	fi
done
exit $fail
