#!/usr/bin/env bash
# Style variables at runtime (task 265): modules/html_ui/examples/style_variables changes --accent from script and checks that a theme
# item, a linked Control override, an HtmlView page, a 2D sprite, a shader uniform, particles, a 3D material and a light all followed,
# in the same call, and that clearing the value brings the style sheet's own back.
#   1. in the project:  godot --headless --path <copy> -- --selftest
#   2. packed, as an export carries it: --export-pack, then the pack run on its own (--main-pack) from another folder
#   3. MUTATE=1 (the control): the scene's links removed, the same check must FAIL, so it can
#   SHOTS=<folder>: two windowed stills (Xvfb, the sheet's colour and a cycled one)
#   VIDEO=<file>: the cycle as a clip (Godot's movie writer, H.264)
# EDITOR_BIN overrides the editor.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../webgpu_tests/lib/silent.sh"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp -r "$ROOT/modules/html_ui/examples/style_variables" "$WORK/project"
rm -rf "$WORK/project/.godot"
if [ -n "${MUTATE:-}" ]; then
	sed -i '/^metadata\/_stylesheet_links = {/,/^}/d' "$WORK/project/main.tscn"
	echo "MUTATE: the scene's own links are gone, the check must fail"
fi
"$EDITOR" --headless --path "$WORK/project" --import >/dev/null 2>&1 || true

run_check() { # <label> <command...>
	local label="$1"; shift
	local out
	out="$(timeout 120 "$@" 2>&1)"
	echo "$out" | grep -E "\[SV-TEST\] (FAIL|PASS|FAILED)|SCRIPT ERROR" | sed "s/^/[$label] /"
	echo "$out" | grep -q "\[SV-TEST\] PASS"
}

FAILED=0
run_check project "$EDITOR" --headless --path "$WORK/project" -- --selftest || FAILED=1

cat > "$WORK/project/export_presets.cfg" <<PRESET
[preset.0]

name="Linux"
platform="Linux"
runnable=true
advanced_options=false
dedicated_server=false
custom_features=""
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path=""
encryption_include_filters=""
encryption_exclude_filters=""
encrypt_pck=false
encrypt_directory=false

[preset.0.options]

binary_format/embed_pck=false
PRESET
if "$EDITOR" --headless --path "$WORK/project" --export-pack "Linux" "$WORK/game.pck" >"$WORK/export.log" 2>&1 && [ -s "$WORK/game.pck" ]; then
	mkdir -p "$WORK/elsewhere"
	(cd "$WORK/elsewhere" && run_check pack "$EDITOR" --headless --main-pack "$WORK/game.pck" -- --selftest) || FAILED=1
else
	echo "[pack] the export failed:"; tail -5 "$WORK/export.log"; FAILED=1
fi

if [ -n "${SHOTS:-}${VIDEO:-}" ]; then
	command -v xvfb-run >/dev/null || { echo "SKIP windowed -- xvfb-run not installed"; exit 2; }
	if [ -n "${VIDEO:-}" ]; then
		mkdir -p "$(dirname "$VIDEO")"
		timeout 300 xvfb-run -a -s "-screen 0 1280x720x24" "$EDITOR" --path "$WORK/project" --resolution 1280x720 --fixed-fps 30 --write-movie "$WORK/clip.avi" --quit-after 240 -- --cycle >"$WORK/video.log" 2>&1
		grep -E "ERROR|SHADER" "$WORK/video.log" | grep -v "leaked" | head
		ffmpeg -loglevel error -y -i "$WORK/clip.avi" -c:v libx264 -pix_fmt yuv420p -crf 22 -preset medium -movflags +faststart "$VIDEO" && echo "video: $VIDEO"
	fi
	if [ -n "${SHOTS:-}" ]; then
		mkdir -p "$SHOTS"
		timeout 300 xvfb-run -a -s "-screen 0 1280x720x24" "$EDITOR" --path "$WORK/project" --resolution 1280x720 --fixed-fps 30 --write-movie "$WORK/shots.avi" --quit-after 70 -- --cycle >"$WORK/shots.log" 2>&1
		ffmpeg -loglevel error -y -i "$WORK/shots.avi" -vf "select='eq(n,20)+eq(n,50)'" -vsync 0 "$SHOTS/accent_%d.png" && echo "shots: $SHOTS"
	fi
fi
[ "$FAILED" = 0 ] && echo "style variables: all checks passed" || echo "style variables: FAILED"
exit $FAILED
