#!/usr/bin/env bash
# Blur radii of the painter on each renderer (task 619, 749), three checks:
#  1. The table. Measures the variance of each mip level of the back buffer on a hard edge (probe.gd) and compares it with the numbers
#     paint/canvas_painter.cpp (_filter_lod_variances) holds for the renderer: compute_path for Forward+, raster_path for Mobile and for
#     Compatibility (both blur the mips with the same 13-tap kernel: measured, they agree to 0.5%). Levels 1 to 5 are judged (the last two
#     levels of the table are extrapolated: the picture is not wide enough for a Gaussian of 260 px and the 8 bit buffer cannot show its slope).
#  2. The radii. blur() and backdrop-filter blur() of 1.5 to 20 px (the pixel harness's blur_edges and backdrop_blur_edges) are drawn and the
#     variance of each edge is read back: it must be the radius squared as Chrome draws it (edges.py --check: within 80% to 125%, where
#     Chrome's own spread is 79% to 109%). Before the Compatibility fixes (drivers/gles3/rasterizer_canvas_gles3.cpp, effects/copy_effects.cpp, storage/texture_storage.cpp) it was 35% to 66% from 3 px up; with the back buffer's mip chain (task 749) and its RGBA8 format (task 772, a two-bit alpha cut the blur's tails: 66% at 8 px) and the corrected table (task 749, part three) it is 87% to 104%, judged from 80%.
#  3. The profile (profile.gd, profile.py, task 749): the blurred bar's edge and a blurred 24 px square of 2 to 32 px, as the standard deviation of their profile and the
#     10-90% width, within 5% and 6% of the Gaussian of the radius (Chrome 159 on the GPU: 99% to 101%).
#     And the shape (task 749, part four): two dots and a 45 degree edge, blurred by 4 to 32 px, against the sharp picture blurred by a true
#     Gaussian: the dots' difference and how round they stay, the edge's difference and what ripples along it (the pattern of the mip grid).
# Windowed under Xvfb (Vulkan; OpenGL for Compatibility), about 20 s each.
#
#   run.sh [<godot editor binary>] [forward_plus|mobile|gl_compatibility ...]
#   TOLERANCE=0.25 run.sh      the share of a level's variance the table may be off by (default 0.1)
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
	python3 -I - "$root/modules/html_ui/paint/canvas_painter.cpp" "$log" "$m" "${MUTATE:+forward_plus}" "${TOLERANCE:-0.1}" <<'PY' || status=1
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
	# Every renderer measures 87% to 104% since the table was corrected (task 749: it was 66% to 110% on Mobile and Compatibility): from 80%.
	low=0.8
	python3 -I "$here/edges.py" --check ${MUTATE:+--mutate} --min-share "$low" "$shots" | sed "s/^/$m: /" || status=1
	# 3. The profile (task 749): a blurred edge and a blurred square of 2 to 32 px, as numbers (standard deviation, 10-90% width) against the
	#    Gaussian of the radius that Chrome draws. The variance of 2. does not see a sharp middle with long tails, and a blur of 4 px that drew 3.6 px.
	prof="$(mktemp -d)"
	XDG_CONFIG_HOME="$cfg/c" XDG_DATA_HOME="$cfg/d" XDG_CACHE_HOME="$cfg/k" PULSE_SINK=claude_silent \
		xvfb-run -a -s "-screen 0 800x600x24" timeout 120 "$binary" --path "$here" --rendering-driver "$driver" --rendering-method "$m" \
		--resolution 400x300 --disable-vsync -s res://profile.gd -- "$prof" >/dev/null 2>&1
	python3 -I "$here/profile.py" --check ${MUTATE:+--mutate} "$prof" | sed "s/^/$m: /" || status=1
	rm -rf "$log" "$cfg" "$shots" "$prof"
done
exit $status
