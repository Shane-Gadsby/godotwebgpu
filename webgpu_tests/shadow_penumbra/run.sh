#!/usr/bin/env bash
# Soft sun shadows: penumbra widths and the MetaHuman hair shell (task 1129), and the penumbra of a pole's shadow from
# the contact to 3 m, with the cascades and the shadow clipmap (task 1131, project/pole.gd), at the default quality, at
# Soft High and from the cinematic preset's top tier, whose finer trace has to be within 5% at 3 m (task 1172).
# A thin roof under a low sun (task 1188, project/roof.gd) lets no light through to what is under it.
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
for variant in cascade clipmap; do
	# A thin roof under a low sun lets none of it through, at the default quality and at the finer trace (task 1188).
	for filter in 1 4; do
		run res://roof.tscn -- --variant="$variant" --filter="$filter" | grep -E '^(PASS|FAIL|RESULT)|SCRIPT ERROR'
		[ "${PIPESTATUS[0]}" = 0 ] || fail=1
	done
	for size in 0.5 2; do
		# The default quality (the cheaper trace), Soft High (the finer one) and the cinematic preset's top tier.
		for quality in --filter=2 --filter=4 --preset=1; do
			run res://pole.tscn -- --variant="$variant" --size="$size" "$quality" | grep -E '^(PASS|FAIL|POLE|RESULT)|SCRIPT ERROR'
			[ "${PIPESTATUS[0]}" = 0 ] || fail=1
		done
	done
done
exit $fail
