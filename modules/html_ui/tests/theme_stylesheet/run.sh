#!/usr/bin/env bash
# Theme linked to a style sheet, in a windowed editor under Xvfb (modules/html_ui/DESIGN.md "Theme from a style sheet"): the Theme
# editor shows the items the sheet decides as linked (read only, Go to Rule, Unlink), Go to Rule opens the sheet at the line, a save of
# the sheet changes the theme, Unlink makes an item an ordinary one. With PLAY=1 the project also runs from the editor and the sheet is
# edited under it: the running game must print "[GAME] theme changed" for each edit. SHOTS=<folder> keeps stills of the editor.
# EDITOR_BIN overrides the editor. Runs on a scratch copy of examples/theme_stylesheet.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../../../webgpu_tests/lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp -r "$ROOT/modules/html_ui/examples/theme_stylesheet" "$WORK/project"
mkdir -p "$WORK/project/addons/theme_stylesheet_test"
cp "$HERE/addon/"* "$WORK/project/addons/theme_stylesheet_test/"
cat >> "$WORK/project/project.godot" <<'CFG'

[editor_plugins]

enabled=PackedStringArray("res://addons/theme_stylesheet_test/plugin.cfg")
CFG
if [[ -n "${SHOTS:-}" ]]; then mkdir -p "$SHOTS"; export THEME_TEST_SHOTS="$SHOTS"; fi
[[ "${PLAY:-}" == "1" ]] && export THEME_TEST_PLAY=1
"$EDITOR" --headless --path "$WORK/project" --import >/dev/null 2>&1 || true
timeout 300 xvfb-run -a -s "-screen 0 1920x1080x24" "$EDITOR" --editor --path "$WORK/project" --resolution 1280x1000 2>&1 | grep -E "\[THEME-TEST\]|\[GAME\]|SCRIPT ERROR|ERROR:|Vulkan"
exit "${PIPESTATUS[0]}"
