#!/usr/bin/env bash
# Is a button's text in the middle of its box, natively, in HtmlView and in Chrome (same sheet: examples/theme_stylesheet/style.css)?
# Renders native Buttons (project theme from the sheet) and an HtmlView with the same buttons in one Godot window on Xvfb (Vulkan), the
# same page in headless Chrome, and measures where each text sits (centre/measure.py). The sheet's font is "Noto Sans", a system font:
# a machine without it measures the fallback. EDITOR_BIN overrides the editor.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../../../webgpu_tests/lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
SHEET_DIR="${SHEET_DIR:-$ROOT/modules/html_ui/examples/theme_stylesheet}"
WORK="$(mktemp -d)"
trap '[[ -z "${KEEP:-}" ]] && rm -rf "$WORK"' EXIT
mkdir -p "$WORK/project"
cp "$SHEET_DIR/style.css" "$SHEET_DIR/theme.tres" "$HERE/centre/centre.gd" "$WORK/project/"
cat > "$WORK/project/project.godot" <<'CFG'
config_version=5

[application]

config/name="button centre"

[gui]

theme/custom="res://theme.tres"
CFG
GOUT="$(timeout 120 xvfb-run -a -s "-screen 0 640x200x24" "$EDITOR" --path "$WORK/project" --resolution 640x200 -s res://centre.gd -- "$WORK/godot.png" 2>&1)"
COUT="$(node "$HERE/centre/chrome.mjs" "$WORK/project" "$WORK/chrome.png" 2>&1)"
G="$(grep '^RECTS ' <<<"$GOUT" | head -1 | cut -c7-)"
C="$(grep '^RECTS ' <<<"$COUT" | head -1 | cut -c7-)"
[[ -n "$G" && -n "$C" ]] || { echo "FAIL no rectangles: godot: $GOUT chrome: $COUT" | head -20; exit 1; }
if [[ -n "${KEEP:-}" ]]; then cp "$WORK/godot.png" "$KEEP/button_centre_godot.png"; cp "$WORK/chrome.png" "$KEEP/button_centre_chrome.png"; fi
python3 "$HERE/centre/measure.py" "$WORK/godot.png" "$WORK/chrome.png" "$G" "$C"
