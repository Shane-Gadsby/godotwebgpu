#!/usr/bin/env bash
# The GPU side of painting (tasks 715, 716, 717, 720), on the pictures: each fixture page is drawn with the painter's speed-ups off
# (GODOT_HTML_UI_ORDER=0 GODOT_HTML_UI_SHADOW_RING=0 GODOT_HTML_UI_COPY_RECT=0 GODOT_HTML_UI_ATLAS=0 GODOT_HTML_UI_TEXT_TEXTURE=0 GODOT_HTML_UI_QUIET_LAYERS=0 GODOT_HTML_UI_GROW=0 GODOT_HTML_UI_SHADER_CLIP=0 GODOT_HTML_UI_FOLD_FILTER=0) and on, and the two pictures must be the
# same (no pixel off by more than TOLERANCE, default 3, in any channel). The draw calls of the list must fall, and the pixels the render
# target copies cover (the engine's verbose "Back buffer copies" line) too. With BASELINE=<editor binary> the pictures of the build before the
# change (its shaders included) are compared as well. Vulkan, Forward+, under Xvfb, about 40 s.
#
#   run.sh [<godot editor binary>] [forward_plus|mobile|gl_compatibility]
#   MUTATE=1 run.sh        proves the picture check can fail (compares a fixture with another one's picture)
#   BASELINE=<binary> run.sh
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
shoot() { # <binary> <out> <log> <env...>
	local bin=$1 out=$2 log=$3
	shift 3
	XDG_CONFIG_HOME="$cfg/c" XDG_DATA_HOME="$cfg/d" XDG_CACHE_HOME="$cfg/k" PULSE_SINK=claude_silent env "$@" \
		xvfb-run -a -s "-screen 0 1024x768x24" timeout 300 "$bin" --path "$here" --rendering-driver "$driver" --rendering-method "$renderer" \
		--resolution 800x600 --disable-vsync --verbose -s res://gpu.gd -- --warmup 30 --frames 6 --shots "$out" >"$log" 2>&1
}
shoot "$binary" "$work/off" "$work/off.log" GODOT_HTML_UI_ORDER=0 GODOT_HTML_UI_SHADOW_RING=0 GODOT_HTML_UI_COPY_RECT=0 GODOT_HTML_UI_ATLAS=0 GODOT_HTML_UI_TEXT_TEXTURE=0 GODOT_HTML_UI_QUIET_LAYERS=0 GODOT_HTML_UI_GROW=0 GODOT_HTML_UI_SHADER_CLIP=0 GODOT_HTML_UI_FOLD_FILTER=0
shoot "$binary" "$work/on" "$work/on.log" X=1
# The view moved, turned and scaled after its page was drawn: the clips drawn by shader follow it with no replay.
shoot_moved() { # <out> <log> <env...>
	local out=$1 log=$2
	shift 2
	XDG_CONFIG_HOME="$cfg/c" XDG_DATA_HOME="$cfg/d" XDG_CACHE_HOME="$cfg/k" PULSE_SINK=claude_silent env "$@" \
		xvfb-run -a -s "-screen 0 1024x768x24" timeout 300 "$binary" --path "$here" --rendering-driver vulkan --rendering-method forward_plus \
		--resolution 800x600 --disable-vsync --verbose -s res://gpu.gd -- --warmup 30 --frames 6 --scenes clips,filters --move 37,21,4,0.85 --shots "$out" >"$log" 2>&1
}
shoot_moved "$work/moved_off" "$work/moved_off.log" GODOT_HTML_UI_SHADER_CLIP=0 GODOT_HTML_UI_FOLD_FILTER=0
shoot_moved "$work/moved_on" "$work/moved_on.log" X=1
[ -n "${BASELINE:-}" ] && shoot "$BASELINE" "$work/base" "$work/base.log" X=1
python3 -I - "$work" "${MUTATE:-0}" "${TOLERANCE:-3}" "${BASELINE:+1}" "$driver" <<'PY'
import re, sys, os
from PIL import Image, ImageChops
work, mutate, tol, has_base, gl = sys.argv[1], sys.argv[2] == "1", int(sys.argv[3]), sys.argv[4] == "1", sys.argv[5] == "opengl3"
def bench(path):
    for line in open(path):
        if line.startswith("BENCH "):
            import json
            return json.loads(line[6:])
    return {}
def copies(path):
    # the last "Back buffer copies: N, P pixels" a scene logged; the engine prints one for each frame that copied
    last = None
    for line in open(path):
        m = re.match(r"Back buffer copies: (\d+), (\d+) pixels", line)
        if m:
            last = (int(m.group(1)), int(m.group(2)))
    return last
status = 0
off, on = bench(work + "/off.log"), bench(work + "/on.log")
if not off or not on:
    print("gpu_paint: FAIL no BENCH line (see the logs)")
    for k in ("off", "on"):
        os.system("tail -5 %s/%s.log" % (work, k))
    sys.exit(1)
names = sorted(on)
def diff(a, b, tol=tol):
    ia, ib = Image.open(a).convert("RGBA"), Image.open(b).convert("RGBA")
    d = ImageChops.difference(ia, ib)
    px = d.load()
    worst, bad = 0, 0
    for y in range(d.height):
        for x in range(d.width):
            m = max(px[x, y])
            worst = max(worst, m)
            bad += 1 if m > tol else 0
    return worst, bad
for n in names:
    other = "off/" + n + ".png"
    if mutate:
        other = "off/" + names[(names.index(n) + 1) % len(names)] + ".png"
    worst, bad = diff("%s/on/%s.png" % (work, n), "%s/%s" % (work, other))
    line = "gpu_paint: %-12s on against off: worst channel difference %3d, %d pixels over %d; draws %d -> %d" % (n, worst, bad, tol, off[n]["draws"], on[n]["draws"])
    if bad and gl and n == "layers":
        line += "  differs on Compatibility (its blur of a filter group, board task 749; not judged)"
    elif bad:
        line += "  FAIL"
        status = 1
    print(line)
    if has_base:
        base = bench(work + "/base.log")
        worst, bad = diff("%s/on/%s.png" % (work, n), "%s/base/%s.png" % (work, n))
        print("gpu_paint: %-12s on against the build before: worst %3d, %d pixels over %d%s" % (n, worst, bad, tol, "  FAIL" if bad else ""))
        status = 1 if bad else status
if on["list_icons"]["draws"] >= off["list_icons"]["draws"]:
    print("gpu_paint: FAIL the list draws as many calls ordered as not (%d, %d)" % (on["list_icons"]["draws"], off["list_icons"]["draws"]))
    status = 1
if "layers" in on and on["layers"]["total_draws"] >= off["layers"]["total_draws"]:
    print("gpu_paint: FAIL the quiet layers cost as many draws as rendering them every frame (%d, %d)" % (on["layers"]["total_draws"], off["layers"]["total_draws"]))
    status = 1
elif "layers" in on:
    print("gpu_paint: layers: draws of every viewport in a frame %d -> %d" % (off["layers"]["total_draws"], on["layers"]["total_draws"]))
for n in ("clips", "filters"):
    # A group is drawn offscreen and resampled into a turned, scaled view; the shader is exact there: a little more room (the same as the pixel tier's).
    mtol = 8
    worst, bad = diff("%s/moved_on/%s.png" % (work, n), "%s/moved_off/%s.png" % (work, n), mtol) if os.path.exists("%s/moved_on/%s.png" % (work, n)) else (255, -1)
    if mutate:
        worst, bad = diff("%s/moved_on/%s.png" % (work, n), "%s/off/backdrop.png" % work, mtol)
    print("gpu_paint: %-12s moved view, on against off: worst channel difference %3d, %d pixels over %d%s" % (n, worst, bad, mtol, "  FAIL" if bad else ""))
    status = 1 if bad else status
for n, key in (("clips", "shader_clips"), ("filters", "folded_filters")):
    if n in on:
        print("gpu_paint: %s: offscreen passes in a frame %d -> %d, canvas groups %d -> %d, %s %d, draws %d -> %d" % (n, off[n]["passes"], on[n]["passes"], off[n]["groups"], on[n]["groups"], key, on[n][key], off[n]["total_draws"], on[n]["total_draws"]))
        if on[n]["passes"] >= off[n]["passes"] or on[n][key] == 0:
            print("gpu_paint: FAIL the %s scene still makes as many offscreen passes as it did with the groups" % n)
            status = 1
off_c, on_c = copies(work + "/off.log"), copies(work + "/on.log")
print("gpu_paint: back buffer copies (last frame that copied): off %s, on %s" % (off_c, on_c))
# The engine logs its back buffer copies in the RenderingDevice renderers only; OpenGL is judged on its pictures and draw counts.
if not gl and (not off_c or not on_c or on_c[1] * 2 > off_c[1]):
    print("gpu_paint: FAIL the copies of the render target are not smaller")
    status = 1
print("gpu_paint: " + ("PASS" if status == 0 else "FAIL"))
sys.exit(status)
PY
