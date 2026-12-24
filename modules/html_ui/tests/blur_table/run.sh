#!/usr/bin/env bash
# Blur radii of the painter on each renderer (task 619), two checks:
#  1. The table. Measures the variance of each mip level of the back buffer on a hard edge (probe.gd) and compares it with the numbers
#     paint/canvas_painter.cpp (_filter_lod_variances) holds for the renderer: compute_path for Forward+, raster_path for Mobile and for
#     Compatibility (both blur the mips with the same 13-tap kernel: measured, they agree to 2%). Levels 1 to 5 are judged (the last two
#     levels of the table are extrapolated: the picture is not wide enough for a Gaussian of 260 px and the 8 bit buffer cannot show its slope).
#  2. The radii. blur() and backdrop-filter blur() of 1.5 to 20 px (the pixel harness's blur_edges and backdrop_blur_edges) are drawn and the
#     variance of each edge is read back: it must be the radius squared as Chrome draws it (edges.py --check: within 70% to 125%, where
#     Chrome's own spread is 79% to 109%). Before the Compatibility fixes (drivers/gles3/rasterizer_canvas_gles3.cpp, effects/copy_effects.cpp, storage/texture_storage.cpp) it was 35% to 66% from 3 px up; with the back buffer's mip chain (task 749) and its RGBA8 format (task 772, a two-bit alpha cut the blur's tails: 66% at 8 px) it is 86% to 110%, and Compatibility is judged from 80%, the others from 70% (Compatibility fails that with either fix taken out).
# Windowed under Xvfb (Vulkan; OpenGL for Compatibility), about 15 s each.
#
#   run.sh [<godot editor binary>] [forward_plus|mobile|gl_compatibility ...]
#   TOLERANCE=0.25 run.sh      the share of a level's variance the table may be off by (default 0.2)
#   MUTATE=1 run.sh            judges every renderer against the Forward+ table and radii against 100% to 101%: both checks must fail
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/../../../.." && pwd)"
binary="${1:-$root/bin/godot.linuxbsd.editor.x86_64}"
shift || true
methods=("$@")
[ ${#methods[@]} -eq 0 ] && methods=(forward_plus mobile gl_compatibility)
status=0
for m in "${methods[@]}"; do
	driver=vulkan
	[ "$m" = gl_compatibility ] && driver=opengl3
	log="$(mktemp)"
	cfg="$(mktemp -d)"
	XDG_CONFIG_HOME="$cfg/c" XDG_DATA_HOME="$cfg/d" XDG_CACHE_HOME="$cfg/k" PULSE_SINK=claude_silent \
		xvfb-run -a -s "-screen 0 2560x200x24" timeout 120 "$binary" --path "$here" --rendering-driver "$driver" --rendering-method "$m" \
		--resolution 2048x64 --disable-vsync -s res://probe.gd >"$log" 2>&1
	python3 -I - "$root/modules/html_ui/paint/canvas_painter.cpp" "$log" "$m" "${MUTATE:+forward_plus}" "${TOLERANCE:-0.2}" <<'PY' || status=1
import re, sys
src, log, method, forced, tol = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], float(sys.argv[5])
text = open(src).read()
def table(name):
    m = re.search(r"static const float %s\[8\] = \{([^}]*)\}" % name, text)
    return [float(x.strip().rstrip("f")) for x in m.group(1).split(",")] if m else None
names = {"forward_plus": "compute_path", "mobile": "raster_path", "gl_compatibility": "raster_path"}
want = table(names[forced or method]) or table("raster_path")
got = {}
for line in open(log):
    m = re.match(r"blur_table: (\d+) ([\d.eE+-]+)", line)
    if m:
        got[int(m.group(1))] = float(m.group(2))
if len(got) < 8 or not any("blur_table: done" in l for l in open(log)):
    print("%s: the probe did not finish" % method)
    for l in open(log):
        if "ERROR" in l or "Mobile" in l or "Compat" in l:
            print("   ", l.rstrip())
    sys.exit(1)
bad = 0
for level in range(1, 6):
    off = abs(got[level] - want[level]) / want[level]
    mark = "ok " if off <= tol else "OFF"
    bad += off > tol
    print("%s level %d: measured %9.1f  table %9.1f  (%+.0f%%) %s" % (method, level, got[level], want[level], 100 * (got[level] / want[level] - 1), mark))
sys.exit(1 if bad else 0)
PY
	# The radii.
	shots="$(mktemp -d)"
	XDG_CONFIG_HOME="$cfg/c" XDG_DATA_HOME="$cfg/d" XDG_CACHE_HOME="$cfg/k" PULSE_SINK=claude_silent \
		xvfb-run -a -s "-screen 0 800x600x24" timeout 120 "$binary" --path "$root/modules/html_ui/tests/pixel" --rendering-driver "$driver" --rendering-method "$m" \
		--resolution 400x300 --disable-vsync -s res://shot.gd -- blur_edges backdrop_blur_edges --out "$shots" >/dev/null 2>&1
	# Compatibility has the same kernel as Mobile and measures 86% to 110% (a back buffer of RGB10_A2 gave 66% at 8 px, board task 749): from 80%.
	low=0.7
	[ "$m" = gl_compatibility ] && low=0.8
	python3 -I "$here/edges.py" --check ${MUTATE:+--mutate} --min-share "$low" "$shots" | sed "s/^/$m: /" || status=1
	rm -rf "$log" "$cfg" "$shots"
done
exit $status
