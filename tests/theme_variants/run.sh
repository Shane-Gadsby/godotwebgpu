#!/usr/bin/env bash
# Theme variants (task 266): modules/html_ui/examples/theme_variants has one style sheet with a dark @media block and
# [data-theme="high-contrast"] and [data-theme="colour-blind"] blocks. ThemeDB.set_theme_variant() and set_root_font_scale() must
# change the native Controls and the HtmlView page together.
#   1. in the project:  godot --headless --path <copy> -- --selftest
#   2. packed, as an export carries it: --export-pack, then the pack run on its own (--main-pack) from another folder
#   3. the editor preview: a windowed editor under Xvfb, Project > Tools > Preview Theme Variant (addon/theme_variants_test)
#   MUTATE=1 (the control): the dark block's condition is made one that never holds, the same checks must FAIL
#   SHOTS=<folder>: stills of the running game in each variant and a larger rem (Xvfb), EDITOR_SHOTS=<folder> the editor's
#   VIDEO=<file>: the game switching at runtime as a clip (Godot's movie writer, H.264); EDITOR_VIDEO=<file> the editor's (x11grab)
# EDITOR_BIN overrides the editor.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../webgpu_tests/lib/silent.sh"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp -r "$ROOT/modules/html_ui/examples/theme_variants" "$WORK/project"
rm -rf "$WORK/project/.godot"
if [ -n "${MUTATE:-}" ]; then
	sed -i 's/@media (prefers-color-scheme: dark)/@media (prefers-color-scheme: sepia)/' "$WORK/project/style.css"
	echo "MUTATE: the dark block never applies, the check must fail"
fi
"$EDITOR" --headless --path "$WORK/project" --import >/dev/null 2>&1 || true

run_check() { # <label> <command...>
	local label="$1"; shift
	local out
	out="$(timeout 120 "$@" 2>&1)"
	echo "$out" | grep -E "\[TV-TEST\] (FAIL|PASS|FAILED)|SCRIPT ERROR" | sed "s/^/[$label] /"
	echo "$out" | grep -q "\[TV-TEST\] PASS"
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
		timeout 300 xvfb-run -a -s "-screen 0 1280x720x24" "$EDITOR" --path "$WORK/project" --resolution 1280x720 --fixed-fps 30 --write-movie "$WORK/clip.avi" --quit-after 440 -- --cycle >"$WORK/video.log" 2>&1
		grep -E "ERROR|SHADER" "$WORK/video.log" | grep -v "leaked" | head
		ffmpeg -loglevel error -y -i "$WORK/clip.avi" -c:v libx264 -pix_fmt yuv420p -crf 22 -preset medium -movflags +faststart "$VIDEO" && echo "video: $VIDEO"
	fi
	if [ -n "${SHOTS:-}" ]; then
		mkdir -p "$SHOTS"
		# --cycle holds each look 1.4 s (42 frames at 30 fps) after a first second: frames in the middle of each hold.
		timeout 300 xvfb-run -a -s "-screen 0 1280x720x24" "$EDITOR" --path "$WORK/project" --resolution 1280x720 --fixed-fps 30 --write-movie "$WORK/shots.avi" --quit-after 440 -- --cycle >"$WORK/shots.log" 2>&1
		ffmpeg -loglevel error -y -i "$WORK/shots.avi" -vf "select='eq(n,30)+eq(n,72)+eq(n,114)+eq(n,156)+eq(n,198)+eq(n,240)+eq(n,282)+eq(n,324)+eq(n,366)'" -vsync 0 "$SHOTS/variant_%d.png" && echo "shots: $SHOTS"
	fi
fi

# The editor preview.
command -v xvfb-run >/dev/null || { echo "SKIP editor -- xvfb-run not installed"; [ "$FAILED" = 0 ] && exit 0 || exit 1; }
mkdir -p "$WORK/project/addons"
cp -r "$ROOT/tests/theme_variants/addon/theme_variants_test" "$WORK/project/addons/"
printf '\n[editor_plugins]\n\nenabled=PackedStringArray("res://addons/theme_variants_test/plugin.cfg")\n' >> "$WORK/project/project.godot"
[ -n "${EDITOR_SHOTS:-}" ] && mkdir -p "$EDITOR_SHOTS"
export TV_OUT="${EDITOR_SHOTS:-}"
export TV_SLOW=0
[ -n "${EDITOR_VIDEO:-}" ] && TV_SLOW=1
export WORK EDITOR EDITOR_VIDEO EDITOR_ARGS
OUTPUT="$(timeout 300 xvfb-run -a -s "-screen 0 1920x1080x24" bash -c '
	if [ -n "${EDITOR_VIDEO:-}" ]; then
		mkdir -p "$(dirname "$EDITOR_VIDEO")"
		ffmpeg -loglevel error -y -f x11grab -framerate 25 -video_size 1920x1080 -i "$DISPLAY" -c:v libx264 -pix_fmt yuv420p -preset veryfast -crf 24 -movflags +frag_keyframe+empty_moov "$EDITOR_VIDEO" &
		FF=$!
	fi
	"$EDITOR" --editor --path "$WORK/project" --rendering-driver opengl3 ${EDITOR_ARGS:-} --position 0,0 --resolution 1920x1080 2>&1 | grep -E "\[TV-EDIT\]|SCRIPT ERROR|ERROR:|could not be loaded"
	RC=${PIPESTATUS[0]}
	[ -n "${FF:-}" ] && { kill -INT $FF; wait $FF 2>/dev/null; }
	exit $RC')"
echo "$OUTPUT" | grep -E "FAIL|DONE|first difference|SCRIPT ERROR|ERROR:" | sed "s/^/[editor] /"
echo "$OUTPUT" | grep -q "\[TV-EDIT\] DONE 0" || FAILED=1
[ "$FAILED" = 0 ] && echo "theme variants: all checks passed" || echo "theme variants: FAILED"
exit $FAILED
