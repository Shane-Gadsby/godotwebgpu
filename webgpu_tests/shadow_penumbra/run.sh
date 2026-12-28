#!/usr/bin/env bash
# Soft sun shadows: penumbra widths and the MetaHuman hair shell (task 1129), and the penumbra of a pole's shadow 3 m along
# it with the cascades (task 1131, project/pole.gd).
# Native Forward+ under Xvfb on the real GPU, a few seconds. Usage: webgpu_tests/shadow_penumbra/run.sh [editor binary] [metahuman_shaders.h]
set -eu
dir="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$dir/../.." && pwd)"
godot="${1:-$root/bin/godot.linuxbsd.editor.x86_64}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
cp -r "$dir/project" "$work/project"
export XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
run() {
	timeout 300 xvfb-run -a -s "-screen 0 1920x1080x24" "$godot" --path "$work/project" --rendering-driver vulkan \
		--audio-driver Dummy "$@"
}
fail=0
run -- "${2:-$root/modules/metahuman/editor/metahuman_shaders.h}" || fail=1
for variant in cascade; do
	for size in 2; do
		run res://pole.tscn -- --variant="$variant" --size="$size" | grep -E '^(PASS|FAIL|POLE|RESULT)|SCRIPT ERROR'
		[ "${PIPESTATUS[0]}" = 0 ] || fail=1
	done
done
exit $fail
