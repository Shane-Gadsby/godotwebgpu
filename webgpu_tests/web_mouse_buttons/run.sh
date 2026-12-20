#!/usr/bin/env bash
# Mouse buttons whose release the browser never sends (Vivaldi's back, forward and rocker gesture): exports project/ with the
# nothreads web template in bin/, has the page swallow chosen mouseup events and fails if a button stays held, or if a normal
# click, a chord or a touch is released early or twice. Needs the editor and bin/godot.web.template_release.wasm32.nothreads.zip
# built from this tree; runs a headed Chrome under Xvfb (~20 s). EDITOR_BIN overrides the editor.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TIER="$ROOT/webgpu_tests/web_mouse_buttons"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
[[ -f "$ROOT/bin/godot.web.template_release.wasm32.nothreads.zip" ]] || { echo "missing bin/godot.web.template_release.wasm32.nothreads.zip" >&2; exit 1; }
"$EDITOR" --headless --path "$TIER/project" --import >/dev/null 2>&1 || true
rm -rf "$TIER/export" && mkdir -p "$TIER/export"
"$EDITOR" --headless --path "$TIER/project" --export-release "Web" "$TIER/export/index.html" >/dev/null 2>&1
[[ -f "$TIER/export/index.html" ]] || { echo "export produced no index.html" >&2; exit 1; }
cd "$TIER" && exec xvfb-run -a -s "-screen 0 1280x720x24" node run.mjs "$@"
