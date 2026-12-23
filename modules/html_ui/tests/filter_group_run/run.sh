#!/usr/bin/env bash
# Filter groups draw in canvas group runs (task 508, 528). (Its icons are <img>s with drop-shadows, which draw without a group since task 548:
# the shots here set GODOT_HTML_UI_IMG_SHADOW=0 to keep them groups, and tests/img_shadow_run is the check on the shortcut.) The pixel harness's filter and opacity fixtures are rendered four ways: with the
# runs (as shipped), with groups that overlap kept out of the run's back buffer pass instead of drawn elsewhere in the buffer
# (GODOT_NO_CANVAS_GROUP_SHIFT=1), with groups only run when they stand next to each other (also GODOT_NO_CANVAS_GROUP_HOIST=1) and with no
# runs at all (GODOT_NO_CANVAS_GROUP_RUNS=1), and with the run's children drawn after the items waiting on the target instead of before
# them and cleared by a pass of their own (GODOT_NO_CANVAS_GROUP_PREPASS=1 and GODOT_NO_CANVAS_GROUP_PASSCLEAR=1, task 533). The five pictures must be the same, and the fixture of filtered icons must take fewer group
# passes (runs and groups drawn alone) with each step: all of it, without groups drawn elsewhere, next to each other only, none. Windowed
# under Xvfb on Vulkan Forward+ (about 20 s).
#
#   run.sh [<godot editor binary>] [forward_plus|mobile|gl_compatibility]
#   MUTATE=1 run.sh                       proves the picture check can fail (compares a fixture with another one's picture)
#   GODOT_NO_CANVAS_GROUP_SHIFT=1 run.sh  proves the pass count check can fail (the shipped way is then the one without shifts)
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/../../../.." && pwd)"
binary="${1:-$root/bin/godot.linuxbsd.editor.x86_64}"
# The renderer (task 619): forward_plus (default), mobile or gl_compatibility, as the second argument or RENDERER=.
renderer="${2:-${RENDERER:-forward_plus}}"
driver=vulkan
case "$renderer" in
forward_plus | mobile) ;;
gl_compatibility) driver=opengl3 ;;
*) echo "unknown renderer $renderer (forward_plus, mobile, gl_compatibility)" >&2; exit 64 ;;
esac
fixtures=(filter_group_run filter_shift filter_dropshadow filter_color filter_chain filter_nested filter_nested_clip opacity_group_run drop_shadow_many)
work="$(mktemp -d)"
cfg="$(mktemp -d)"
trap 'rm -rf "$work" "$cfg"' EXIT
shot() { # <out> <env...>
	local out=$1
	shift
	XDG_CONFIG_HOME="$cfg/c" XDG_DATA_HOME="$cfg/d" XDG_CACHE_HOME="$cfg/k" PULSE_SINK=claude_silent GODOT_HTML_UI_IMG_SHADOW=0 env "$@" \
		xvfb-run -a -s "-screen 0 1024x768x24" timeout 300 "$binary" --path "$root/modules/html_ui/tests/pixel" --rendering-driver "$driver" \
		--rendering-method "$renderer" --resolution 400x300 --disable-vsync --verbose -s res://shot.gd -- "${fixtures[@]}" --out "$out" 2>&1 |
		grep -E "^  |^shot:|^Canvas group runs|SHADER ERROR|^ERROR" | grep -v leaked
}
shot "$work/on" X=1 >"$work/on.log"
shot "$work/noshift" GODOT_NO_CANVAS_GROUP_SHIFT=1 >"$work/noshift.log"
shot "$work/near" GODOT_NO_CANVAS_GROUP_SHIFT=1 GODOT_NO_CANVAS_GROUP_HOIST=1 >"$work/near.log"
shot "$work/off" GODOT_NO_CANVAS_GROUP_RUNS=1 >"$work/off.log"
shot "$work/nopre" GODOT_NO_CANVAS_GROUP_PREPASS=1 GODOT_NO_CANVAS_GROUP_PASSCLEAR=1 >"$work/nopre.log"
python3 -I - "$work" "${MUTATE:-0}" "$driver" <<'PY'
import re, sys
from PIL import Image, ImageChops
work, mutate, gl = sys.argv[1], sys.argv[2] == "1", sys.argv[3] == "opengl3"
# The pass counts come from the canvas renderer of the RenderingDevice (its "Canvas group runs" line); the OpenGL one logs none, so there only the pictures are judged.
def groups(path):
    # per fixture: groups drawn alone and groups drawn in runs, from the last frame logged before its shot
    d, last = {}, None
    for line in open(path):
        m = re.match(r"Canvas group runs: (\d+) runs of (\d+) groups, (\d+) groups drawn alone(?:.*, (\d+) runs drawn before the items waiting, (\d+) runs cleared in their pass)?", line)
        if m:
            last = (int(m.group(1)), int(m.group(2)), int(m.group(3)), int(m.group(4) or 0), int(m.group(5) or 0))
        m = re.match(r"\s+(\w+): \d+x\d+ draws=(\d+)", line)
        if m:
            d[m.group(1)] = last or (0, 0, 0, 0, 0)
    return d
on, noshift, near, off, nopre = (groups("%s/%s.log" % (work, k)) for k in ("on", "noshift", "near", "off", "nopre"))
if not on or set(on) != set(off) or set(on) != set(near) or set(on) != set(noshift) or set(on) != set(nopre):
    print("filter_group_run: FAIL: no shots (%s / %s / %s / %s)" % (sorted(on), sorted(noshift), sorted(near), sorted(off)))
    sys.exit(1)
bad = 0
for name in sorted(on):
    other = "filter_dropshadow" if mutate and name == "filter_group_run" else name
    ref = Image.open("%s/off/%s.png" % (work, other)).convert("RGB")
    same = True
    for kind in ("on", "noshift", "near", "nopre"):
        if ImageChops.difference(Image.open("%s/%s/%s.png" % (work, kind, name)).convert("RGB"), ref).getbbox() is not None:
            same = False
    print("filter_group_run: %-20s runs %2d of %2d groups, alone %2d | no shifts: runs %2d of %2d, alone %2d | near-only: runs %2d of %2d, alone %2d | none: alone %2d | children first: %d, off: %d  %s" % (name, on[name][0], on[name][1], on[name][2], noshift[name][0], noshift[name][1], noshift[name][2], near[name][0], near[name][1], near[name][2], off[name][2], on[name][3], nopre[name][3], "same picture" if same else "PICTURE DIFFERS"))
    bad += not same
passes = lambda t: t[0] + t[2] # a run takes the passes of one group
for n in () if gl else ("filter_group_run", "filter_shift"):
    if n in on and not (passes(on[n]) < passes(noshift[n]) and passes(noshift[n]) <= passes(near[n]) and passes(near[n]) + 3 <= passes(off[n]) and off[n][1] == 0):
        print("filter_group_run: FAIL: the passes %s takes (runs and groups alone) should fall at each step, runs %d, without shifts %d, next to each other only %d, none %d" % (n, passes(on[n]), passes(noshift[n]), passes(near[n]), passes(off[n])))
        bad += 1
# A page with something drawn before its icons draws the icons' children first, one pass fewer on the target (and none with the switch).
if not gl and not (on["filter_group_run"][3] > 0 and nopre["filter_group_run"][3] == 0 and on["filter_group_run"][4] > 0 and nopre["filter_group_run"][4] == 0):
    print("filter_group_run: FAIL: filter_group_run should draw its run's children before the items waiting on the target and clear the back buffer in their pass (%d, %d) and not with the switches (%d, %d)" % (on["filter_group_run"][3], on["filter_group_run"][4], nopre["filter_group_run"][3], nopre["filter_group_run"][4]))
    bad += 1
print("filter_group_run: %s" % ("FAIL" if bad else "PASS"))
sys.exit(1 if bad else 0)
PY
