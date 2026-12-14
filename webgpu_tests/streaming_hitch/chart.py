"""Frame-time graph (main thread Main::iteration ms per frame, from GODOT_HITCH_LOG=0 logs) as SVG then PNG.
usage: chart.py out.png label1=file1.err label2=file2.err ...   (all runs overlaid, stacked in rows)"""

import re
import subprocess
import sys

pat = re.compile(
    r"\[hitch\] t=([\d.]+) frame [\d.]+ ms: physics [\d.]+ process [\d.]+ rs_sync [\d.]+ rs_draw [\d.]+ cpu ([\d.]+) \|"
)


def load(path, skip=3.0):
    pts = []
    for line in open(path, errors="replace"):
        m = pat.match(line)
        if m:
            pts.append((float(m.group(1)), float(m.group(2))))
    if not pts:
        return []
    t0 = pts[0][0]
    return [(t - t0, ms) for t, ms in pts if t - t0 > skip]


def main():
    out = sys.argv[1]
    runs = [a.split("=", 1) for a in sys.argv[2:]]
    ymax = 16.0
    W, H = 1400, 190 * len(runs) + 70
    colors = ["#c0392b", "#2980b9", "#27ae60", "#8e44ad"]
    svg = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" font-family="sans-serif" font-size="12">',
        f'<rect width="{W}" height="{H}" fill="#fafafa"/>',
        f'<text x="20" y="24" font-size="16" font-weight="bold">Main thread CPU time per frame (dev build), flying 250 m/s over streamed 250 m sections (clipped at {ymax:.0f} ms)</text>',
    ]
    left, right = 70, W - 20
    for k, (label, path) in enumerate(runs):
        pts = load(path)
        top = 50 + k * 190
        h = 150
        tmax = max(t for t, _ in pts) if pts else 1
        svg.append(f'<text x="{left}" y="{top - 6}" font-weight="bold" fill="{colors[k % 4]}">{label}</text>')
        svg.append(f'<rect x="{left}" y="{top}" width="{right - left}" height="{h}" fill="white" stroke="#ccc"/>')
        for v in (0, 4, 8.3, 16):
            y = top + h - v / ymax * h
            dash = ' stroke-dasharray="4 3"' if v == 8.3 else ""
            col = "#e67e22" if v == 8.3 else "#ddd"
            svg.append(f'<line x1="{left}" x2="{right}" y1="{y:.1f}" y2="{y:.1f}" stroke="{col}"{dash}/>')
            svg.append(f'<text x="{left - 6}" y="{y + 4:.1f}" text-anchor="end">{v:g} ms</text>')
        svg.append(
            f'<text x="{right - 4}" y="{top + h - v_y(8.3, ymax, h) + 14:.1f}" text-anchor="end" fill="#e67e22">120 Hz budget (8.3 ms)</text>'
        )
        # Draw the frames: vertical ticks, tall ones stand out.
        for t, ms in pts:
            if ms < 2.5:
                continue
            x = left + t / tmax * (right - left)
            y = top + h - min(ms, ymax) / ymax * h
            svg.append(
                f'<line x1="{x:.1f}" x2="{x:.1f}" y1="{top + h}" y2="{y:.1f}" stroke="{colors[k % 4]}" stroke-width="1.5"/>'
            )
        over = sum(1 for _, ms in pts if ms > 4)
        mx = max(ms for _, ms in pts) if pts else 0
        svg.append(
            f'<text x="{left + 8}" y="{top + 16}" fill="#333">max {mx:.1f} ms, frames over 4 ms: {over}, over 8.3 ms: {sum(1 for _, ms in pts if ms > 8.3)} (frames under 2.5 ms not drawn)</text>'
        )
    svg.append("</svg>")
    open(out + ".svg", "w").write("\n".join(svg))
    subprocess.check_call(["rsvg-convert", "-o", out, out + ".svg"])


def v_y(v, ymax, h):
    return v / ymax * h


main()
