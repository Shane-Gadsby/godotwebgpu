#!/usr/bin/env bash
# Project > Tools > Add UI Kit in a windowed editor under Xvfb, on a scratch project. SHOTS=<folder> keeps stills of the dialog.
# EDITOR_BIN overrides the editor.
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../../../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/project/addons/addkit_test"
printf 'config_version=5\n\n[application]\n\nconfig/name="add kit"\n\n[editor_plugins]\n\nenabled=PackedStringArray("res://addons/addkit_test/plugin.cfg")\n' > "$WORK/project/project.godot"
cp "$HERE/addon/"* "$WORK/project/addons/addkit_test/"
if [[ -n "${SHOTS:-}" ]]; then mkdir -p "$SHOTS"; export ADDKIT_SHOTS="$SHOTS"; fi
"$EDITOR" --headless --path "$WORK/project" --import >/dev/null 2>&1 || true
timeout 120 xvfb-run -a -s "-screen 0 1920x1080x24" "$EDITOR" --editor --path "$WORK/project" --resolution 1280x900 2>&1 | grep -E "\[ADDKIT\]|SCRIPT ERROR|${GREP_EXTRA:-NEVERMATCH}"
exit "${PIPESTATUS[0]}"
