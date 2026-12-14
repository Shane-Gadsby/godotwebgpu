#!/usr/bin/env bash
# Designer test (task 294): the UI screen's visual page designer in a windowed editor under Xvfb, driven by real mouse drags on a scratch
# copy of the project. Prints [DESIGN-TEST] lines; exit 1 when one failed or the run did not finish.
#   OUT=<folder>  screenshots there
#   KEEP_LOG=<file>  copy of the editor's whole log
#   VIDEO=<file>  also a clip of the run (ffmpeg x11grab, H.264)
# EDITOR_BIN overrides the editor.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../webgpu_tests/lib/silent.sh"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp -r "$ROOT/tests/html_ui_designer/project" "$WORK/project"
mkdir -p "$WORK/project/.godot/editor" "$WORK/xdg/config" "$WORK/xdg/data" "$WORK/xdg/cache"
cat > "$WORK/project/.godot/editor/editor_layout.cfg" <<EOL
[ScriptEditor]
open_scripts=[]
selected_script=""
EOL
"$EDITOR" --headless --path "$WORK/project" --import >/dev/null 2>&1 || true
export DESIGN_TEST=1 DESIGN_OUT="${OUT:-}" WORK EDITOR VIDEO
export XDG_CONFIG_HOME="$WORK/xdg/config" XDG_DATA_HOME="$WORK/xdg/data" XDG_CACHE_HOME="$WORK/xdg/cache"
[ -n "$DESIGN_OUT" ] && mkdir -p "$DESIGN_OUT"
LOG="$WORK/editor.log"
export LOG
timeout 420 xvfb-run -a -s "-screen 0 1600x1000x24" bash -c '
	unset WAYLAND_DISPLAY
	if [ -n "${VIDEO:-}" ]; then
		ffmpeg -loglevel error -y -f x11grab -framerate 25 -video_size 1600x1000 -i "$DISPLAY" -c:v libx264 -pix_fmt yuv420p -preset veryfast -crf 24 -movflags +frag_keyframe+empty_moov "$VIDEO" &
		FF=$!
	fi
	"$EDITOR" --editor --path "$WORK/project" --rendering-driver opengl3 --position 0,0 --resolution 1600x1000 > "$LOG" 2>&1
	[ -n "${FF:-}" ] && { kill -INT $FF; wait $FF 2>/dev/null; }
	true'
[ -n "${KEEP_LOG:-}" ] && cp "$LOG" "$KEEP_LOG"
grep -E "\[DESIGN-TEST\]|SCRIPT ERROR" "$LOG"
grep -q "\[DESIGN-TEST\] DONE" "$LOG" || { echo "[DESIGN-TEST] the run did not finish"; tail -15 "$LOG"; exit 1; }
grep -q "\[DESIGN-TEST\] FAIL" "$LOG" && exit 1
exit 0
