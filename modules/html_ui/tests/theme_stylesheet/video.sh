#!/usr/bin/env bash
# A clip of the Theme-from-a-style-sheet harness (run.sh with PLAY=1): the editor on the left, the running game on the right, the
# sheet edited in the script editor and from outside. VIDEO=<out.mp4> (H.264). The game is 960x720 here so both fit 1920x1080.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../../../webgpu_tests/lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
OUT="${VIDEO:?VIDEO=<out.mp4>}"
WORK="$(mktemp -d)"
# The add-on changes editor settings (game window placement): keep them out of the user's own ~/.config/godot.
export XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" XDG_CACHE_HOME="$WORK/cache"
trap 'rm -rf "$WORK"' EXIT
cp -r "$ROOT/modules/html_ui/examples/theme_stylesheet" "$WORK/project"
mkdir -p "$WORK/project/addons/theme_stylesheet_test"
cp "$HERE/addon/"* "$WORK/project/addons/theme_stylesheet_test/"
sed -i 's|viewport_width=1280|viewport_width=960|' "$WORK/project/project.godot"
cat >> "$WORK/project/project.godot" <<'CFG'

[editor_plugins]

enabled=PackedStringArray("res://addons/theme_stylesheet_test/plugin.cfg")
CFG
"$EDITOR" --headless --path "$WORK/project" --import >/dev/null 2>&1 || true
export THEME_TEST_PLAY=1 THEME_TEST_ONLY_PLAY=1 EDITOR WORK OUT
timeout 400 xvfb-run -a -s "-screen 0 1920x1080x24" bash -c '
  ffmpeg -loglevel error -y -f x11grab -framerate 15 -video_size 1920x1080 -i "$DISPLAY" -c:v libx264 -pix_fmt yuv420p -crf 23 "$OUT.raw.mp4" &
  FF=$!
  sleep 1
  "$EDITOR" --editor --path "$WORK/project" --resolution 960x1040 --position 0,0 2>&1 | grep -E "\[THEME-TEST\]|\[GAME\]|SCRIPT ERROR|ERROR:|Vulkan"
  kill -INT $FF; wait $FF 2>/dev/null
'
ffmpeg -loglevel error -y -i "$OUT.raw.mp4" -c:v libx264 -pix_fmt yuv420p -crf 23 -movflags +faststart "$OUT" && rm -f "$OUT.raw.mp4"
ls -la "$OUT"
