#!/usr/bin/env bash
# A filtered <img> with a chain of blur-free drop-shadows draws as shifted silhouettes of its picture, with no canvas group (task 548).
# The pixel harness's img_shadow fixture (24 icons: whole and fractional offsets, several colours, scaled, rotated, clipped, in transformed, faded and rounded parents) is rendered
# with the shortcut (as shipped) and without it (GODOT_HTML_UI_IMG_SHADOW=0: every filter is a group), and img_shadow_keep (filters
# that must stay groups: a blur, a fade, a translucent later shadow, other filters, a rounded box, a background, a border) with it, without
# it and with the shortcut forced on every one (GODOT_HTML_UI_IMG_SHADOW=force). img_shadow_black (task 567: 12 icons whose filter starts with
# brightness(0), the cookbook's locked icons) is compared the same way, with and without the shortcut. Checks, windowed under Xvfb on Vulkan Forward+ (~20 s):
#  - img_shadow: 7 canvas groups with the shortcut (24 without it), and per icon the picture differs from the group's by no more
#    than the bounds below: whole pixel offsets by rounding, fractions in the edge pixels only, a transform not at all (it keeps the group);
#  - img_shadow_black: 1 canvas group with the shortcut (12 without it), the icon under a scale keeping its own, and per icon the same bounds;
#  - img_shadow_keep: the same picture with and without the shortcut, the same groups; forced on, the cells it must not take differ.
#
#   run.sh [<godot editor binary>] [forward_plus|mobile|gl_compatibility]
#   FORCE=1 run.sh     the shortcut is forced on img_shadow_keep in the shipped run: the check that it keeps its groups must fail
#   MUTATE=1 run.sh    compares each icon with its neighbour's picture: the check on the pictures must fail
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
work="$(mktemp -d)"
cfg="$(mktemp -d)"
trap 'rm -rf "$work" "$cfg"' EXIT
# A colour-only filter (a bare brightness(0) icon) is folded into the colours and a rounded clip of runs is drawn by shader since task 717, and neither makes a group: the two switches keep the
# counts below about this shortcut alone.
shot() { # <out> <mode>
	local out=$1 mode=$2
	XDG_CONFIG_HOME="$cfg/c" XDG_DATA_HOME="$cfg/d" XDG_CACHE_HOME="$cfg/k" PULSE_SINK=claude_silent GODOT_HTML_UI_IMG_SHADOW="$mode" GODOT_HTML_UI_FOLD_FILTER=0 GODOT_HTML_UI_SHADER_CLIP=0 \
		xvfb-run -a -s "-screen 0 1024x768x24" timeout 300 "$binary" --path "$root/modules/html_ui/tests/pixel" --rendering-driver "$driver" \
		--rendering-method "$renderer" --resolution 400x300 --disable-vsync --verbose -s res://shot.gd -- img_shadow img_shadow_black img_shadow_keep --out "$out" 2>&1 |
		grep -E "^  img_shadow|^shot:|^Canvas group runs|SHADER ERROR|^ERROR" | grep -v leaked
}
shot "$work/on" "${FORCE:+force}" >"$work/on.log"
shot "$work/off" 0 >"$work/off.log"
shot "$work/force" force >"$work/force.log"
python3 -I - "$work" "${MUTATE:-0}" "$driver" <<'PY'
import re, sys
from PIL import Image, ImageChops
work, mutate, gl = sys.argv[1], sys.argv[2] == "1", sys.argv[3] == "opengl3"
# The group counts come from the canvas renderer of the RenderingDevice (its "Canvas group runs" line); the OpenGL one logs none, so there only the pictures are judged.

def groups(path):
    # per fixture: the canvas groups of the last frame logged before its shot (in runs and drawn alone)
    d, last = {}, None
    for line in open(path):
        m = re.match(r"Canvas group runs: \d+ runs of (\d+) groups, (\d+) groups drawn alone", line)
        if m:
            last = int(m.group(1)) + int(m.group(2))
        m = re.match(r"\s+(\w+): \d+x\d+ draws=(\d+)", line)
        if m:
            d[m.group(1)] = last or 0
    return d

on, off, force = (groups("%s/%s.log" % (work, k)) for k in ("on", "off", "force"))
if set(on) != {"img_shadow", "img_shadow_black", "img_shadow_keep"} or set(off) != set(on) or set(force) != set(on):
    print("img_shadow_run: FAIL: no shots (%s / %s / %s)" % (sorted(on), sorted(off), sorted(force)))
    sys.exit(1)
img = lambda kind, name: Image.open("%s/%s/%s.png" % (work, kind, name)).convert("RGB")

def cell(i):  # the 60 px cell of icon i in both fixtures (6 to a row)
    x, y = 10 + 60 * (i % 6), 10 + 60 * (i // 6)
    return (x, y, x + 60, y + 60)

def diff(a, b, i, other=None):
    # (largest channel difference, pixels differing by more than 8 levels) in cell i of a against cell `other` (default i) of b
    d = ImageChops.difference(a.crop(cell(i)), b.crop(cell(i if other is None else other)))
    px = list(d.getdata())
    return max(max(p) for p in px), sum(1 for p in px if max(p) > 8)

# What each icon may differ by (levels of the largest channel, pixels over 8 levels). Both paths draw the picture at the offset: the group
# reads its picture back bilinearly at a fraction of a device pixel and the shortcut resamples the texture there. On whole pixels they
# agree to rounding (measured: 4 levels at most, none over 8); at fractions of a pixel (cells 6-9: 0.5, 1.5, 1.3 and 0.7, 2.25 and 1.75) the
# edge pixels of the outline differ (measured: up to 102 levels, 55 to 129 pixels), and the group's are as far from Chrome's as the
# shortcut's are (tests/pixel/compare.py: the same mean, 2.7 and 2.7 for 0.5 px). Under a scale or a rotation (cells 13, 14, 18, 19) the
# shortcut was further from Chrome than the group (1.99 against 1.19), so those keep the group and are the same picture.
whole = (4, 0)
bounds = {i: whole for i in range(24)}
for i in (6, 7, 8, 9):
    bounds[i] = (120, 160)
for i in (13, 14, 18, 19):
    bounds[i] = (0, 0)
bad = 0
# The same for the 12 icons of img_shadow_black (a black silhouette under the shadows): cells 6, 7 and 10 are at fractions, cell 8 is scaled
black_bounds = {i: whole for i in range(12)}
for i in (6, 7, 10):
    black_bounds[i] = (120, 160)
black_bounds[8] = (0, 0)
a, b = img("on", "img_shadow"), img("off", "img_shadow")
ba, bb = img("on", "img_shadow_black"), img("off", "img_shadow_black")
for name, pa, pb, count, table in (("icon", a, b, 24, bounds), ("black icon", ba, bb, 12, black_bounds)):
    for i in range(count):
        m, n = diff(pa, pb, i, (i + 1) % count if mutate else None)
        ok = m <= table[i][0] and n <= table[i][1]
        print("img_shadow_run: %s %2d: largest difference %3d levels, %3d pixels over 8 levels (allowed %d, %d) %s" % (name, i, m, n, table[i][0], table[i][1], "ok" if ok else ("differs on Compatibility (board task 749, not judged)" if gl else "TOO FAR")))
        bad += not ok and not gl
# 24 groups without the shortcut (the rounded and the filtered parents' own two among them); with it the four icons under a transform keep
# theirs, the faded parent is one group (it holds an icon that overlaps its shadows), and the two parents' own stay: 7
if not gl and (on["img_shadow"] != 7 or off["img_shadow"] != 24):
    print("img_shadow_run: FAIL: img_shadow should draw 7 canvas groups with the shortcut and 24 without it (%d, %d)" % (on["img_shadow"], off["img_shadow"]))
    bad += 1
# img_shadow_black: the one icon under a scale keeps its group, the other 11 draw none
if not gl and (on["img_shadow_black"] != 1 or off["img_shadow_black"] != 12):
    print("img_shadow_run: FAIL: img_shadow_black should draw 1 canvas group with the shortcut and 12 without it (%d, %d)" % (on["img_shadow_black"], off["img_shadow_black"]))
    bad += 1
# The icons that must stay groups: unchanged by the switch, changed by forcing it where the shortcut would differ.
ka, kb, kf = img("on", "img_shadow_keep"), img("off", "img_shadow_keep"), img("force", "img_shadow_keep")
if ImageChops.difference(ka, kb).getbbox() is not None or on["img_shadow_keep"] != off["img_shadow_keep"]:
    print("img_shadow_run: FAIL: img_shadow_keep (a blur, a fade, a translucent later shadow, other filters, a brightness that is not a leading 0, a rounded box, a background, a border) is drawn differently with the shortcut: %s, groups %d against %d" % (ImageChops.difference(ka, kb).getbbox(), on["img_shadow_keep"], off["img_shadow_keep"]))
    bad += 1
for i, what in ((0, "a blur"), (1, "a fade"), (2, "a translucent later shadow")):
    m, n = diff(kf, kb, i)
    print("img_shadow_run: forced on %-27s: %3d levels, %4d pixels over one level %s" % (what, m, n, "(the check can fail)" if n > 0 else "NOT DIFFERENT: the test cannot tell"))
    bad += n == 0
print("img_shadow_run: %s" % ("FAIL" if bad else "PASS"))
sys.exit(1 if bad else 0)
PY
