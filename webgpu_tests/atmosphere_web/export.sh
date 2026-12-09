#!/usr/bin/env bash
# Exports project/ for the web with the editor and the nothreads release template in bin/.
#   ./export.sh <outdir> [debug|release] [project|project_plain]    (default release, project) -> <outdir>/index.html
# Under xvfb-run with Vulkan, not --headless, so the export-time shader baker runs as it does for a user.
# EDITOR_BIN overrides the editor.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
PROJ="$ROOT/webgpu_tests/atmosphere_web/${3:-project}"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
OUT="$1"
KIND="${2:-release}"
[[ -x "$EDITOR" ]] || { echo "no editor at $EDITOR" >&2; exit 1; }
[[ -f "$ROOT/bin/godot.web.template_$KIND.wasm32.nothreads.zip" ]] || { echo "missing bin/godot.web.template_$KIND.wasm32.nothreads.zip" >&2; exit 1; }
# Exported from a throwaway copy: a previous export from another editor build leaves its baked shader groups in the
# project's .godot, and the shader pack takes them along (a 4x bigger pack that is not what this engine bakes).
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/project"
for f in "$PROJ"/*; do cp -r "$f" "$WORK/project/"; done
sed -i "s|\.\./\.\./\.\./bin|$ROOT/bin|" "$WORK/project/export_presets.cfg"
PROJ="$WORK/project"
"$EDITOR" --headless --path "$PROJ" --import >/dev/null 2>&1 || true
rm -rf "$OUT"
mkdir -p "$OUT"
xvfb-run -a "$EDITOR" --path "$PROJ" --rendering-driver vulkan --export-$KIND "Web" "$OUT/index.html" >"$OUT/../export_$KIND.log" 2>&1
[[ -f "$OUT/index.html" ]] || { echo "export produced no index.html (see $OUT/../export_$KIND.log)" >&2; exit 1; }
echo "exported ($KIND) -> $OUT"
