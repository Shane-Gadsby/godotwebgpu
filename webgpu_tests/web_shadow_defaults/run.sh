#!/usr/bin/env bash
# The Compatibility renderer on the web takes lighter shadow defaults than the desktop (board task 863): a 2048
# directional atlas, a 2048 positional atlas and the hard filter, and keeps any value the project set itself.
# Exports the fixture with a WebGL 2 template and reads the GL calls of the exported page in Chrome.
# Usage: run.sh [template zip] [editor binary]
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
ZIP="${1:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.webgl.zip}"
export OUT="${OUT:-$(mktemp -d)}"
bash "$HERE/export.sh" "$ZIP" ${2:+"$2"}
xvfb-run -a -s "-screen 0 1920x1080x24" node "$HERE/run.mjs" --mode check --out "$OUT" "$OUT"/{defaults,handset,webtag}
