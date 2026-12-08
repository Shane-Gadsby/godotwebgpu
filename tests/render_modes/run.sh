#!/usr/bin/env bash
# Compiles a spatial shader with each render_mode on its own, on Forward+ and Mobile, in a windowed editor build under
# Xvfb (shaders compile only with a RenderingDevice), and fails on any shader compile error. The modes are read from
# servers/rendering/shader_types.cpp, so a new mode is covered without touching this test.
#
#   tests/render_modes/run.sh [editor binary]     (default: the newest bin/godot.linuxbsd.editor*)
#
# Why: render_mode ambient_light_disabled stopped compiling on Forward+ when micro shadows read a value declared
# inside the GI block (webgpu_notes/TASKS.md §4.59), and nothing exercised that mode.
set -euo pipefail
# Keep this run's sound off the speakers (lib/silent.sh).
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/../../webgpu_tests/lib/silent.sh"
root="$(cd "$(dirname "$0")/../.." && pwd)"
editor="${1:-$(ls -t "$root"/bin/godot.linuxbsd.editor*.x86_64 2>/dev/null | head -1)}"
[[ -x "$editor" ]] || { echo "No editor binary (pass one as the first argument)" >&2; exit 2; }

# One entry per mode: a flag ("unshaded") or name_value for an enum ("blend_add", "depth_test_disabled").
modes="$(python3 - "$root/servers/rendering/shader_types.cpp" <<'PY'
import re, sys
src = open(sys.argv[1]).read()
out = []
for m in re.finditer(r'shader_modes\[RSE::SHADER_SPATIAL\]\.modes\.push_back\(\{ PNAME\("(\w+)"\)(.*?)\}\);', src):
    name, rest = m.group(1), m.group(2)
    values = re.findall(r'"(\w+)"', rest)
    out += [f"{name}_{v}" for v in values] if values else [name]
print(" ".join(out))
PY
)"
[[ -n "$modes" ]] || { echo "Found no spatial render modes in shader_types.cpp" >&2; exit 2; }

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
cp "$(dirname "$0")/main.gd" "$work/main.gd"
cat > "$work/project.godot" <<'P'
config_version=5
[application]
run/main_scene="res://main.tscn"
P
cat > "$work/main.tscn" <<'P'
[gd_scene format=3]
[ext_resource type="Script" path="res://main.gd" id="1"]
[node name="Main" type="Node3D"]
script = ExtResource("1")
P

status=0
for method in forward_plus mobile; do
	log="$work/$method.log"
	RENDER_MODES="$modes" timeout 600 xvfb-run -a -s "-screen 0 640x480x24" "$editor" --path "$work" \
		--rendering-method "$method" --rendering-driver vulkan >"$log" 2>&1 || true
	if ! grep -q "^\[MODES\] done" "$log"; then
		echo "$method: did not finish; log tail:"; tail -20 "$log"; status=1; continue
	fi
	# An error belongs to the last mode announced before it.
	failed="$(awk '/^\[MODES\] mode /{m=$3} /Error compiling|Failed parse|SHADER ERROR/{if (m != "") print m}' "$log" | sort -u)"
	count="$(grep -c '^\[MODES\] mode ' "$log")"
	if [[ -n "$failed" ]]; then
		echo "$method: FAIL, $count modes, shader errors with: $(echo $failed)"
		grep -m3 "error\|undeclared" "$log" | sed 's/^/    /'
		status=1
	else
		echo "$method: PASS, $count modes compiled"
	fi
done
exit $status
