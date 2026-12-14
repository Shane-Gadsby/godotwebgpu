#!/usr/bin/env bash
# Web WebSocket from a second thread (upstream godotengine/godot#123272): exports project/ with the threaded web
# template in bin/, serves it with COOP/COEP beside a local WebSocket server that pushes large messages, and fails if
# the reader thread gets a torn packet or the engine logs "ERR_BUG" from PacketBuffer::read_packet. Needs the editor
# and bin/godot.web.template_release.wasm32.zip built from this tree (~1 min). EDITOR_BIN overrides the editor.
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TIER="$ROOT/webgpu_tests/web_websocket_threads"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
[[ -f "$ROOT/bin/godot.web.template_release.wasm32.zip" ]] || { echo "missing bin/godot.web.template_release.wasm32.zip (threads=yes)" >&2; exit 1; }
"$EDITOR" --headless --path "$TIER/project" --import >/dev/null 2>&1 || true
rm -rf "$TIER/export" && mkdir -p "$TIER/export"
"$EDITOR" --headless --path "$TIER/project" --export-release "Web-Threads" "$TIER/export/index.html" >/dev/null 2>&1
[[ -f "$TIER/export/index.html" ]] || { echo "export produced no index.html" >&2; exit 1; }
cd "$TIER" && exec xvfb-run -a -s "-screen 0 1280x720x24" node run.mjs "$@"
