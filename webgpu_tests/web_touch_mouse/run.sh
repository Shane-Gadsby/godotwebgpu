#!/usr/bin/env bash
# A finger's moves must not also arrive as real mouse moves (board task 605): exports project/ with the nothreads dlink web
# template in bin/, drives Chrome's touch input over CDP and fails if a touch drag gives InputEventMouseMotion with the
# emulate_mouse_from_touch setting off, or with anything but DEVICE_ID_EMULATION when it is on. Needs the editor and
# bin/godot.web.template_release.wasm32.nothreads.dlink.zip built from this tree; headed Chrome under Xvfb (~20 s).
# EDITOR_BIN overrides the editor. CONTROL=1 serves the export without the fix, a run that must fail.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TIER="$ROOT/webgpu_tests/web_touch_mouse"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
[[ -f "$ROOT/bin/godot.web.template_release.wasm32.nothreads.dlink.zip" ]] || { echo "missing bin/godot.web.template_release.wasm32.nothreads.dlink.zip" >&2; exit 1; }
"$EDITOR" --headless --path "$TIER/project" --import >/dev/null 2>&1 || true
rm -rf "$TIER/export" && mkdir -p "$TIER/export"
"$EDITOR" --headless --path "$TIER/project" --export-release "Web" "$TIER/export/index.html" >/dev/null 2>&1
[[ -f "$TIER/export/index.html" ]] || { echo "export produced no index.html" >&2; exit 1; }
cd "$TIER" && exec xvfb-run -a -s "-screen 0 1280x720x24" node run.mjs "$@"
