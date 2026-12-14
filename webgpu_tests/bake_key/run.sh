#!/usr/bin/env bash
# Shader bake key check: the same baked-shader cache key always holds the same bytes.
#
#   webgpu_tests/bake_key/run.sh
#
# Baked shaders are keyed on their source and on GODOT_SHADER_TOOLCHAIN_ID, a hash of the files listed in
# servers/rendering/shader_toolchain.py, not on the commit (webgpu_notes/TASKS.md §2.69). If a file that changes what
# a bake produces is missing from that list, an editor and a template from different commits share a key while the
# bytes differ, and the template silently loads a stale shader. This bakes the Forward+ fixture (a windowed editor
# under Xvfb, Vulkan) and compares every cache entry of its shader pack with reference.txt: an entry whose key is in
# both must have the same SHA-256, or the toolchain list is missing an input.
#
# After a toolchain change no key is shared any more and the check says so (exit 3); refresh the reference with
# WRITE_REFERENCE=1 and commit it with the change. EDITOR_BIN / TEMPLATE pick the binaries (default: this tree's bin/).
# Exit: 0 pass, 1 fail, 2 skip (no xvfb-run), 3 reference out of date.
set -uo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
TEMPLATE="${TEMPLATE:-$ROOT/bin/godot.web.template_release.wasm32.nothreads.zip}"
command -v xvfb-run > /dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
[[ -x "$EDITOR" ]] || { echo "FAIL -- no editor at $EDITOR"; exit 1; }
[[ -f "$TEMPLATE" ]] || { echo "FAIL -- no web template at $TEMPLATE"; exit 1; }

# The editor must be built from this tree's toolchain, or the reference is compared with something else.
tree_id="GodotShaderToolchain:$(python3 "$ROOT/servers/rendering/shader_toolchain.py")"
editor_id="$(grep -aoE "GodotShaderToolchain:[0-9a-f]{64}" "$EDITOR" | head -1)"
[[ "$editor_id" == "$tree_id" ]] || { echo "FAIL -- the editor's shader toolchain (${editor_id:-none}) is not this tree's ($tree_id): rebuild it"; exit 1; }

WORK="$(mktemp -d)"
if [[ "${KEEP:-0}" == 1 ]]; then echo "scratch: $WORK"; else trap 'rm -rf "$WORK"' EXIT; fi
cp -r "$ROOT/webgpu_tests/forward_plus/godot/fp_check" "$WORK/project"
rm -rf "$WORK/project/.godot" "$WORK/project/export_presets.cfg"
mkdir -p "$WORK/export"
cat > "$WORK/project/export_presets.cfg" << PRESET
[preset.0]

name="WebGPU"
platform="Web"
runnable=true
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path="$WORK/export/index.html"
script_export_mode=1

[preset.0.options]

custom_template/debug=""
custom_template/release="$TEMPLATE"
variant/extensions_support=false
variant/thread_support=false
html/export_icon=false
PRESET

# No converter results from an earlier bake: everything this check sees is converted by this build.
export WEBGPU_BAKE_CACHE=0
"$EDITOR" --headless --path "$WORK/project" --import > /dev/null 2>&1 || true
timeout 900 xvfb-run -a -s "-screen 0 1600x900x24" "$EDITOR" --rendering-driver vulkan --path "$WORK/project" \
	--export-release "WebGPU" "$WORK/export/index.html" > "$WORK/editor.log" 2>&1
pack="$WORK/export/index.shaders.pck"
[[ -f "$pack" ]] || { echo "FAIL -- the export baked no shader pack (log: KEEP=1 $0)"; tail -5 "$WORK/editor.log"; exit 1; }

python3 "$HERE/compare.py" "$pack" "$HERE/reference.txt" "$tree_id"
