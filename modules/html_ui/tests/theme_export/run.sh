#!/usr/bin/env bash
# Theme -> style sheet from the editor (modules/html_ui/DESIGN.md "Theme to a style sheet", task 267): a windowed editor under Xvfb right-clicks a
# Theme in the FileSystem dock, uses the Theme editor's button and the Create menu's starter, and a scene is then drawn with Godot's
# default theme and again with the starter sheet as the project theme's stylesheet: the two pictures must be identical.
# SHOTS=<folder> keeps the stills (editor steps, and the scene before and after). EDITOR_BIN overrides the editor.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../../../webgpu_tests/lib/silent.sh"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
EDITOR="${EDITOR_BIN:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
command -v xvfb-run >/dev/null || { echo "SKIP -- xvfb-run not installed"; exit 2; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
SHOTS_DIR="${SHOTS:-$WORK/shots}"
mkdir -p "$SHOTS_DIR"
cp -r "$HERE/project" "$WORK/project"
mkdir -p "$WORK/project/addons/theme_export_test"
cp "$HERE/addon/"* "$WORK/project/addons/theme_export_test/"
cat >> "$WORK/project/project.godot" <<'CFG'

[editor_plugins]

enabled=PackedStringArray("res://addons/theme_export_test/plugin.cfg")
CFG
# Never the user's editor settings.
export XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" XDG_CACHE_HOME="$WORK/cache"
export THEME_EXPORT_SHOTS="$SHOTS_DIR"
"$EDITOR" --headless --path "$WORK/project" --import >/dev/null 2>&1 || true
LOG="$WORK/log.txt"
rc=0
timeout 400 xvfb-run -a -s "-screen 0 1700x1000x24" "$EDITOR" --editor --single-window --path "$WORK/project" --resolution 1600x950 2>&1 | grep -E -A3 "\[THEME-EXPORT\]|SCRIPT ERROR|ERROR:" | tee "$LOG"
[[ ${PIPESTATUS[0]} -ne 0 ]] && rc=1
grep -q "\[THEME-EXPORT\] DONE 0" "$LOG" || rc=1

cp "$WORK/project/default_theme.css" "$SHOTS_DIR/default_theme.editor.css" 2>/dev/null
# The command line writes the same sheet the editor action did.
CLI_OUT="$WORK/cli"
mkdir -p "$CLI_OUT"
"$EDITOR" --headless --path "$WORK/project" --theme-to-css default "$CLI_OUT/default_theme.css" >/dev/null 2>&1
if cmp -s "$CLI_OUT/default_theme.css" "$WORK/project/default_theme.css"; then
	echo "[THEME-EXPORT] the command line writes the editor's sheet PASS"
else
	echo "[THEME-EXPORT] the command line writes the editor's sheet FAIL"
	diff "$CLI_OUT/default_theme.css" "$WORK/project/default_theme.css" | head -10
	rc=1
fi

# The scene with the default theme, and with the starter sheet as the project's theme.
run_scene() {
	SHOT_OUT="$1" timeout 120 xvfb-run -a -s "-screen 0 1000x800x24" "$EDITOR" --path "$WORK/project" --resolution 860x720 res://scene.tscn 2>&1 | grep -E "\[SCENE\]|ERROR" 
}
run_scene "$SHOTS_DIR/scene_default_theme.png"
printf '[gui]\n\ntheme/custom="res://restyled.tres"\n' > "$WORK/project/override.cfg"
run_scene "$SHOTS_DIR/scene_from_sheet.png"
if [[ -s "$SHOTS_DIR/scene_default_theme.png" && -s "$SHOTS_DIR/scene_from_sheet.png" ]]; then
	mean=$(convert "$SHOTS_DIR/scene_default_theme.png" -format "%[fx:mean]" info:)
	if [[ "$mean" == "0" ]]; then echo "[THEME-EXPORT] the scene shot is black: not a result"; rc=1; fi
	diff_px=$(compare -metric AE "$SHOTS_DIR/scene_default_theme.png" "$SHOTS_DIR/scene_from_sheet.png" null: 2>&1)
	if [[ "$diff_px" == "0" ]]; then
		echo "[THEME-EXPORT] the scene is identical with the default theme and with its starter sheet PASS (0 pixels differ)"
	else
		echo "[THEME-EXPORT] the scene is identical with the default theme and with its starter sheet FAIL ($diff_px pixels differ)"
		compare "$SHOTS_DIR/scene_default_theme.png" "$SHOTS_DIR/scene_from_sheet.png" "$SHOTS_DIR/scene_diff.png" 2>/dev/null
		rc=1
	fi
else
	echo "[THEME-EXPORT] the scene shots are missing FAIL"
	rc=1
fi
# The control: the same sheet with its default font size changed must draw differently, or the comparison above proves nothing.
sed 's/^\tfont-size: 16px;/\tfont-size: 22px;/' "$WORK/project/default_theme.css" > "$WORK/project/control.css"
if cmp -s "$WORK/project/default_theme.css" "$WORK/project/control.css"; then echo "[THEME-EXPORT] the control sheet was not changed FAIL"; rc=1; fi
cat > "$WORK/project/control.tres" <<'TRES'
[gd_resource type="Theme" format=3]

[ext_resource type="CssStyleSheet" path="res://control.css" id="1"]

[resource]
stylesheet = ExtResource("1")
TRES
printf '[gui]\n\ntheme/custom="res://control.tres"\n' > "$WORK/project/override.cfg"
run_scene "$SHOTS_DIR/scene_control.png"
diff_control=$(compare -metric AE "$SHOTS_DIR/scene_default_theme.png" "$SHOTS_DIR/scene_control.png" null: 2>&1)
if [[ "$diff_control" =~ ^[0-9]+$ && "$diff_control" -gt 1000 ]]; then
	echo "[THEME-EXPORT] a sheet with another default font size draws differently (control) PASS ($diff_control pixels differ)"
else
	echo "[THEME-EXPORT] a sheet with another default font size draws differently (control) FAIL ($diff_control)"
	rc=1
fi
[[ -n "${SHOTS:-}" ]] && cp "$WORK/project/my_theme.css" "$SHOTS_DIR/" 2>/dev/null
exit $rc
