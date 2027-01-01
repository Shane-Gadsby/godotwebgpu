#!/usr/bin/env bash
# A filtered text box with a chain of blur-free drop-shadows draws its text again in each shadow's colour, moved, with no canvas group (task 560).
# The pixel harness's text_shadow fixture (18 text boxes: whole and fractional offsets, several colours, fonts and sizes, lines, letter-spacing,
# plus six parents: translated, scaled, faded, clipped, rotated, filtered) is rendered with the shortcut (as shipped) and without it
# (GODOT_HTML_UI_IMG_SHADOW=0: every filter is a group), and text_shadow_keep (filters that must stay groups: a blur, a fade, a translucent later
# shadow or text colour, other filters, a background, decorations, a text-shadow, a stroke, inline children, an ellipsis, a border) with it,
# without it and with the shortcut forced on every one (=force). The text_shadow picture is also taken in Chrome (chrome_shot.mjs, headless).
# The folded filter and the shader clip (task 717) are pinned off, as in img_shadow_run: they draw some of these groups in the shader, and this tests the text-shadow shortcut.
# Checks, windowed under Xvfb on Vulkan Forward+ (~30 s):
#  - text_shadow: 5 canvas groups with the shortcut (23 without it), and per cell the picture differs from the group's by no more than the
#    bounds below: whole pixel offsets by rounding, fractions in the edge pixels, and the group path's own clipping of a descender; and the
#    fractional cells are no further from Chrome than the group's;
#  - text_shadow_keep: the same picture with and without the shortcut, the same groups; forced on, the cells it must not take differ.
#
#   run.sh [<godot editor binary>] [forward_plus|mobile|gl_compatibility]
#   FORCE=1 run.sh     the shortcut is forced on text_shadow_keep in the shipped run: the check that it keeps its groups must fail
#   MUTATE=1 run.sh    compares each cell with its neighbour's picture: the check on the pictures must fail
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
shot() { # <out> <mode>
	local out=$1 mode=$2
	XDG_CONFIG_HOME="$cfg/c" XDG_DATA_HOME="$cfg/d" XDG_CACHE_HOME="$cfg/k" PULSE_SINK=claude_silent GODOT_HTML_UI_IMG_SHADOW="$mode" GODOT_HTML_UI_FOLD_FILTER=0 GODOT_HTML_UI_SHADER_CLIP=0 \
		xvfb-run -a -s "-screen 0 1024x768x24" timeout 300 "$binary" --path "$root/modules/html_ui/tests/pixel" --rendering-driver "$driver" \
		--rendering-method "$renderer" --resolution 400x300 --disable-vsync --verbose -s res://shot.gd -- text_shadow text_shadow_keep --out "$out" 2>&1 |
		grep -E "^  text_shadow|^shot:|^Canvas group runs|SHADER ERROR|^ERROR" | grep -v leaked
}
shot "$work/on" "${FORCE:+force}" >"$work/on.log"
shot "$work/off" 0 >"$work/off.log"
shot "$work/force" force >"$work/force.log"
mkdir -p "$work/chrome"
node "$root/modules/html_ui/tests/pixel/chrome_shot.mjs" --out "$work/chrome" text_shadow >"$work/chrome.log" 2>&1 || { cat "$work/chrome.log"; echo "text_shadow_run: FAIL: no Chrome picture"; exit 1; }
python3 -I - "$work" "${MUTATE:-0}" "$driver" <<'PY'
import re, sys
import numpy as np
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
if set(on) != {"text_shadow", "text_shadow_keep"} or set(off) != set(on) or set(force) != set(on):
    print("text_shadow_run: FAIL: no shots (%s / %s / %s)" % (sorted(on), sorted(off), sorted(force)))
    sys.exit(1)
img = lambda kind, name: Image.open("%s/%s/%s.png" % (work, kind, name)).convert("RGB")

def cell(i):  # the box of text i in text_shadow: 18 text boxes (6 to a row, 64 by 36), then the six parents (60 by 48)
    if i < 18:
        x, y = 10 + 64 * (i % 6), 8 + 36 * (i // 6)
        return (x - 4, y - 4, x + 64, y + 40)
    x = 10 + 64 * (i - 18)
    return (x - 4, 116, x + 64, 168)

def diff(a, b, i, other=None):
    # (largest channel difference, pixels differing by more than 8 levels) in cell i of a against cell `other` (default i) of b
    d = ImageChops.difference(a.crop(cell(i)), b.crop(cell(i if other is None else other)))
    px = list(d.getdata())
    return max(max(p) for p in px), sum(1 for p in px if max(p) > 8)

# What each cell may differ by (levels of the largest channel, pixels over 8 levels). On whole pixels the two agree to rounding (measured: 3
# levels at most, none over 8) except where a glyph reaches below its line box: the group's picture ends at the box, so the shadow of a
# descender is cut there, and the shortcut's is not (cells 13 and 15: a row or two under a y and a g, and the cells 19 and 21 below them that
# catch it; measured 198 levels, 8 to 19 pixels). At fractions of a pixel (cells 6-9) the edge pixels of the outline differ (measured: up to
# 176 levels, 285 pixels), the shortcut's being nearer to Chrome's (checked below).
bounds = {i: (4, 0) for i in range(24)}
for i in (6, 7, 8, 9):
    bounds[i] = (200, 340)
for i in (13, 15, 19):
    bounds[i] = (200, 30)
bounds[21] = (30, 6)
bad = 0
a, b = img("on", "text_shadow"), img("off", "text_shadow")
for i in range(24):
    m, n = diff(a, b, i, (i + 1) % 24 if mutate else None)
    ok = m <= bounds[i][0] and n <= bounds[i][1]
    print("text_shadow_run: cell %2d: largest difference %3d levels, %3d pixels over 8 levels (allowed %d, %d) %s" % (i, m, n, bounds[i][0], bounds[i][1], "ok" if ok else ("differs on Compatibility (board task 749, not judged)" if gl else "TOO FAR")))
    bad += not ok and not gl
# Against Chrome: the fractional cells' mean difference is no more than the group's (measured 8.68 against 11.24, 8.27 against 10.13, 2.43 against 4.37, 3.96 against 4.59)
chrome = np.asarray(img("chrome", "text_shadow"), dtype=np.int16)
def mean_to(g, i):
    x0, y0, x1, y1 = cell(i)
    return float(np.abs(np.asarray(g, dtype=np.int16)[y0:y1, x0:x1] - chrome[y0:y1, x0:x1]).max(axis=2).mean())
for i in (6, 7, 8, 9):
    ma, mb = mean_to(a, i), mean_to(b, i)
    ok = ma <= mb + 0.3
    print("text_shadow_run: cell %2d against Chrome: %.2f with the shortcut, %.2f as a group %s" % (i, ma, mb, "ok" if ok else "FURTHER THAN THE GROUP"))
    bad += not ok
# 23 groups without the shortcut (the 18 text boxes, the scaled, faded, rotated and filtered parents' own, ...); with it the text boxes
# under a transform keep theirs and the parents' own stay: 5
if not gl and (on["text_shadow"] != 5 or off["text_shadow"] != 23):
    print("text_shadow_run: FAIL: text_shadow should draw 5 canvas groups with the shortcut and 23 without it (%d, %d)" % (on["text_shadow"], off["text_shadow"]))
    bad += 1
# The boxes that must stay groups: unchanged by the switch, changed by forcing it where the shortcut would differ.
ka, kb, kf = img("on", "text_shadow_keep"), img("off", "text_shadow_keep"), img("force", "text_shadow_keep")
if ImageChops.difference(ka, kb).getbbox() is not None or on["text_shadow_keep"] != off["text_shadow_keep"]:
    print("text_shadow_run: FAIL: text_shadow_keep is drawn differently with the shortcut: %s, groups %d against %d" % (ImageChops.difference(ka, kb).getbbox(), on["text_shadow_keep"], off["text_shadow_keep"]))
    bad += 1
def keep_cell(i):
    x, y = 10 + 64 * (i % 6), 8 + 40 * (i // 6)
    return (x - 4, y - 4, x + 64, y + 44)
for i, what in ((0, "a blur"), (1, "a fade"), (2, "a translucent later shadow"), (5, "translucent text")):
    d = ImageChops.difference(kf.crop(keep_cell(i)), kb.crop(keep_cell(i)))
    px = list(d.getdata())
    m, n = max(max(p) for p in px), sum(1 for p in px if max(p) > 1)
    print("text_shadow_run: forced on %-27s: %3d levels, %4d pixels over one level %s" % (what, m, n, "(the check can fail)" if n > 0 else "NOT DIFFERENT: the test cannot tell"))
    bad += n == 0
print("text_shadow_run: %s" % ("FAIL" if bad else "PASS"))
sys.exit(1 if bad else 0)
PY
