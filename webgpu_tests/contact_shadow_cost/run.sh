#!/usr/bin/env bash
# The contact shadow project setting must cost nothing until a light uses contact shadows (board task 162, upstream
# godotengine/godot#126206, webgpu_notes/TASKS.md 4.126). On native Vulkan Forward+, in a window under Xvfb on the real
# card: a CompositorEffect records whether the normal-roughness buffer (the output of the depth pre-pass that contact
# shadows need) exists, for each combination below. Before the fix the setting alone allocated it and ran that pre-pass
# (+15-20% GPU time in the report). The control arm, a sun that allows them, must see it, or the check proves nothing.
# Also prints each arm's GPU time per frame, for information (not a pass condition: it depends on the card).
# Then positional.gd checks the contact shadows of omni, spot and area lights and the cap on their number (task 1084).
# Usage: run.sh [godot binary]   (default bin/godot.linuxbsd.editor.x86_64); about 30 s.
set -uo pipefail
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../lib/silent.sh"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
GODOT="${1:-$ROOT/bin/godot.linuxbsd.editor.x86_64}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp "$HERE/main.gd" "$HERE/probe.gd" "$HERE/positional.gd" "$WORK/"

fail=0
# name | setting | sun allows | sun has shadows | expected normal_roughness | extra script argument
arm() {
	local name=$1 setting=$2 allow=$3 shadow=$4 want=$5 extra=${6:-}
	printf 'config_version=5\n[application]\nconfig/name="contact_shadow_cost"\n[display]\nwindow/size/viewport_width=1920\nwindow/size/viewport_height=1080\nwindow/vsync/vsync_mode=0\n[rendering]\nrenderer/rendering_method="forward_plus"\nlights_and_shadows/contact_shadow/enabled=%s\n' \
		"$([[ $setting == 1 ]] && echo true || echo false)" > "$WORK/project.godot"
	local log="$WORK/$name.log"
	timeout 120 xvfb-run -a -s "-screen 0 1920x1080x24" "$GODOT" --path "$WORK" --rendering-driver vulkan --audio-driver Dummy \
		-s main.gd -- "allow=$allow" "sun_shadow=$shadow" $extra > "$log" 2>&1
	local rc=$? result
	result="$(grep -o '^RESULT .*' "$log")"
	if [[ $rc == 0 && "$result" == *"normal_roughness=$want "* && "$result" != *"effect_frames=0 "* ]] && ! grep -q 'SCRIPT ERROR\|SHADER ERROR' "$log"; then
		echo "PASS $name: ${result#RESULT }"
	else
		echo "FAIL $name (want normal_roughness=$want, exit $rc): ${result:-no result}"
		grep -m5 'ERROR' "$log"
		fail=1
	fi
}
arm setting_off_sun_allows 0 1 1 0
arm setting_on_no_light_allows 1 0 1 0
arm setting_on_unshadowed_sun_allows 1 1 0 0
arm setting_on_sun_allows_control 1 1 1 1
arm setting_on_lamp_max_0 1 0 0 0 max_positional=0
arm setting_on_lamp_max_4_control 1 0 0 1 max_positional=4

# Omni, spot and area lights' contact shadows (board task 1084): luminance beside a box only a contact shadow can darken.
printf 'config_version=5\n[application]\nconfig/name="contact_shadow_cost"\n[display]\nwindow/size/viewport_width=1280\nwindow/size/viewport_height=720\n[rendering]\nrenderer/rendering_method="forward_plus"\n' > "$WORK/project.godot"
log="$WORK/positional.log"
timeout 120 xvfb-run -a -s "-screen 0 1920x1080x24" "$GODOT" --path "$WORK" --rendering-driver vulkan --audio-driver Dummy \
	-s positional.gd > "$log" 2>&1
rc=$?
grep -E '^(PASS|FAIL|adapter)' "$log"
if [[ $rc != 0 ]] || ! grep -q '^RESULT: PASS' "$log" || grep -q 'SCRIPT ERROR\|SHADER ERROR' "$log"; then
	echo "FAIL positional lights (exit $rc)"
	grep -m5 'ERROR' "$log"
	fail=1
fi

[[ $fail == 0 ]] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $fail
