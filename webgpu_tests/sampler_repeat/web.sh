#!/usr/bin/env bash
# The same checks as run.sh (check.gd) in a web export, on the real GPU in headed Chrome under Xvfb (hold the
# gpu lock): exports web/ with the given template, opens it, and reads the RESULT/CHECK lines from the page console.
#   webgpu_tests/sampler_repeat/web.sh <template.zip> [editor binary]
#   IMG_DIR=<dir> writes the stills (PNG) there
# Unbaked export (--headless): the template's own shaders and the module's runtime shaders are what runs.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
[[ $# -ge 1 ]] || { echo "usage: $0 <template.zip> [editor binary]" >&2; exit 1; }
ZIP="$(realpath "$1")"
EDITOR="${2:-${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.dev.x86_64}}"
[[ -f "$ZIP" && -x "$EDITOR" ]] || { echo "need the template and an editor" >&2; exit 1; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp "$HERE"/web/* "$HERE/check.gd" "$WORK/"
sed -i "s#^custom_template/release=.*#custom_template/release=\"$ZIP\"#" "$WORK/export_presets.cfg"
export XDG_CONFIG_HOME="$WORK/xdg/config" XDG_DATA_HOME="$WORK/xdg/data" XDG_CACHE_HOME="$WORK/xdg/cache"
"$EDITOR" --headless --path "$WORK" --import > /dev/null 2>&1 || true
mkdir -p "$WORK/export"
"$EDITOR" --headless --path "$WORK" --export-release Web "$WORK/export/index.html" > /dev/null 2>&1
[[ -f "$WORK/export/index.html" ]] || { echo "export produced no index.html" >&2; exit 1; }
# Playwright comes from the folder that installed it (scene_smoketest; PW_DIR picks another), found through the working directory.
[[ -n "${IMG_DIR:-}" ]] && export IMG_DIR="$(realpath -m "$IMG_DIR")" # web.mjs runs from the Playwright folder: a relative path would land there
PW_DIR="${PW_DIR:-$ROOT/webgpu_tests/scene_smoketest}"
cd "$PW_DIR" || exit 1
xvfb-run -a -s "-screen 0 1920x1080x24" node "$HERE/web.mjs" "$WORK/export"
