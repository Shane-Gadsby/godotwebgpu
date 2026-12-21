#!/usr/bin/env bash
# Filter groups draw in canvas group runs (task 508, 528). The pixel harness's filter and opacity fixtures are rendered four ways: with the
# runs (as shipped), with groups that overlap kept out of the run's back buffer pass instead of drawn elsewhere in the buffer
# (GODOT_NO_CANVAS_GROUP_SHIFT=1), with groups only run when they stand next to each other (also GODOT_NO_CANVAS_GROUP_HOIST=1) and with no
# runs at all (GODOT_NO_CANVAS_GROUP_RUNS=1). The four pictures must be the same, and the fixture of filtered icons must take fewer group
# passes (runs and groups drawn alone) with each step: all of it, without groups drawn elsewhere, next to each other only, none. Windowed
# under Xvfb on Vulkan Forward+ (about 20 s).
#
#   run.sh [<godot editor binary>]
#   MUTATE=1 run.sh                       proves the picture check can fail (compares a fixture with another one's picture)
#   GODOT_NO_CANVAS_GROUP_SHIFT=1 run.sh  proves the pass count check can fail (the shipped way is then the one without shifts)
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/../../../.." && pwd)"
binary="${1:-$root/bin/godot.linuxbsd.editor.x86_64}"
fixtures=(filter_group_run filter_shift filter_dropshadow filter_color filter_chain filter_nested filter_nested_clip opacity_group_run drop_shadow_many)
work="$(mktemp -d)"
cfg="$(mktemp -d)"
trap 'rm -rf "$work" "$cfg"' EXIT
shot() { # <out> <env...>
	local out=$1
	shift
	XDG_CONFIG_HOME="$cfg/c" XDG_DATA_HOME="$cfg/d" XDG_CACHE_HOME="$cfg/k" PULSE_SINK=claude_silent env "$@" \
		xvfb-run -a -s "-screen 0 1024x768x24" timeout 300 "$binary" --path "$root/modules/html_ui/tests/pixel" --rendering-driver vulkan \
		--rendering-method forward_plus --resolution 400x300 --disable-vsync --verbose -s res://shot.gd -- "${fixtures[@]}" --out "$out" 2>&1 |
		grep -E "^  |^shot:|^Canvas group runs|SHADER ERROR|^ERROR" | grep -v leaked
}
shot "$work/on" X=1 >"$work/on.log"
shot "$work/noshift" GODOT_NO_CANVAS_GROUP_SHIFT=1 >"$work/noshift.log"
shot "$work/near" GODOT_NO_CANVAS_GROUP_SHIFT=1 GODOT_NO_CANVAS_GROUP_HOIST=1 >"$work/near.log"
shot "$work/off" GODOT_NO_CANVAS_GROUP_RUNS=1 >"$work/off.log"
python3 -I - "$work" "${MUTATE:-0}" <<'PY'
import re, sys
from PIL import Image, ImageChops
work, mutate = sys.argv[1], sys.argv[2] == "1"
def groups(path):
    # per fixture: groups drawn alone and groups drawn in runs, from the last frame logged before its shot
    d, last = {}, None
    for line in open(path):
        m = re.match(r"Canvas group runs: (\d+) runs of (\d+) groups, (\d+) groups drawn alone", line)
        if m:
            last = (int(m.group(1)), int(m.group(2)), int(m.group(3)))
        m = re.match(r"\s+(\w+): \d+x\d+ draws=(\d+)", line)
        if m:
            d[m.group(1)] = last or (0, 0, 0)
    return d
on, noshift, near, off = (groups("%s/%s.log" % (work, k)) for k in ("on", "noshift", "near", "off"))
if not on or set(on) != set(off) or set(on) != set(near) or set(on) != set(noshift):
    print("filter_group_run: FAIL: no shots (%s / %s / %s / %s)" % (sorted(on), sorted(noshift), sorted(near), sorted(off)))
    sys.exit(1)
bad = 0
for name in sorted(on):
    other = "filter_dropshadow" if mutate and name == "filter_group_run" else name
    ref = Image.open("%s/off/%s.png" % (work, other)).convert("RGB")
    same = True
    for kind in ("on", "noshift", "near"):
        if ImageChops.difference(Image.open("%s/%s/%s.png" % (work, kind, name)).convert("RGB"), ref).getbbox() is not None:
            same = False
    print("filter_group_run: %-20s runs %2d of %2d groups, alone %2d | no shifts: runs %2d of %2d, alone %2d | near-only: runs %2d of %2d, alone %2d | none: alone %2d  %s" % (name, on[name][0], on[name][1], on[name][2], noshift[name][0], noshift[name][1], noshift[name][2], near[name][0], near[name][1], near[name][2], off[name][2], "same picture" if same else "PICTURE DIFFERS"))
    bad += not same
passes = lambda t: t[0] + t[2] # a run takes the passes of one group
for n in ("filter_group_run", "filter_shift"):
    if n in on and not (passes(on[n]) < passes(noshift[n]) and passes(noshift[n]) <= passes(near[n]) and passes(near[n]) + 3 <= passes(off[n]) and off[n][1] == 0):
        print("filter_group_run: FAIL: the passes %s takes (runs and groups alone) should fall at each step, runs %d, without shifts %d, next to each other only %d, none %d" % (n, passes(on[n]), passes(noshift[n]), passes(near[n]), passes(off[n])))
        bad += 1
print("filter_group_run: %s" % ("FAIL" if bad else "PASS"))
sys.exit(1 if bad else 0)
PY
