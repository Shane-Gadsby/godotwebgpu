#!/usr/bin/env python3
"""Turns a listening clip into a short video for the board: a top-down picture of the listener, the wall and the source
walking past it, with the occlusion the engine measured at that moment, and the clip's sound.

    make_video.py <clip.wav> <trace.json> <label> <out.mp4>

trace.json is what occlusion_clips/clip.gd writes (make_native.sh); label is the title ("Native, occlusion on"). Needs
ffmpeg and Pillow. For the "off" clips pass the "on" trace with --off: the picture shows no measurement.
"""

import json
import subprocess
import sys

from PIL import Image, ImageDraw, ImageFont

FPS = 30
W, H = 960, 540
SCALE = 50.0  # Pixels a metre.
ORIGIN = (W // 2, H - 120)  # The listener.


def font(size):
    for path in ("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/dejavu/DejaVuSans.ttf"):
        try:
            return ImageFont.truetype(path, size)
        except OSError:
            continue
    return ImageFont.load_default()


def to_px(x, z):
    # Listener at ORIGIN looking up the screen (-z is forward).
    return ORIGIN[0] + x * SCALE, ORIGIN[1] + z * SCALE


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    off = "--off" in sys.argv
    clip, trace_path, label, out = args
    trace = json.load(open(trace_path))["trace"]
    seconds = trace[-1][0]
    small, big = font(18), font(26)
    ffmpeg = subprocess.Popen(
        [
            "ffmpeg",
            "-y",
            "-loglevel",
            "error",
            "-f",
            "rawvideo",
            "-pix_fmt",
            "rgb24",
            "-s",
            f"{W}x{H}",
            "-r",
            str(FPS),
            "-i",
            "-",
            "-i",
            clip,
            "-c:v",
            "libx264",
            "-pix_fmt",
            "yuv420p",
            "-c:a",
            "aac",
            "-shortest",
            out,
        ],
        stdin=subprocess.PIPE,
    )
    frames = int(seconds * FPS)
    index = 0
    for f in range(frames):
        t = f / FPS
        while index + 1 < len(trace) and trace[index + 1][0] <= t:
            index += 1
        _, gain, cutoff, x = trace[index]
        img = Image.new("RGB", (W, H), (24, 26, 32))
        d = ImageDraw.Draw(img)
        # The wall: 4 m wide, 0.2 m thick, 3 m in front.
        x0, y0 = to_px(-2, -3.1)
        x1, y1 = to_px(2, -2.9)
        d.rectangle([x0, y0, x1, y1], fill=(170, 120, 90))
        # The path the source walks, and the source.
        px0, py0 = to_px(-7, -6)
        px1, py1 = to_px(7, -6)
        d.line([px0, py0, px1, py1], fill=(70, 74, 86), width=2)
        sx, sy = to_px(x, -6)
        occluded = (not off) and gain < 0.99
        color = (255, 120, 90) if occluded else (110, 200, 130)
        d.ellipse([sx - 12, sy - 12, sx + 12, sy + 12], fill=color)
        # The listener, and the line to the source.
        lx, ly = ORIGIN
        d.line([lx, ly, sx, sy], fill=(120, 124, 140), width=1)
        d.ellipse([lx - 10, ly - 10, lx + 10, ly + 10], fill=(110, 160, 255))
        d.text((lx + 16, ly - 8), "listener", fill=(180, 190, 210), font=small)
        d.text((x1 + 10, (y0 + y1) / 2 - 10), "wall", fill=(210, 170, 140), font=small)
        d.text((24, 20), label, fill=(240, 240, 245), font=big)
        if off:
            d.text((24, 62), "occlusion off: the wall does nothing to the sound", fill=(180, 190, 210), font=small)
        else:
            db = 20 * __import__("math").log10(max(gain, 1e-4))
            d.text((24, 62), f"level {db:+.1f} dB    low-pass {cutoff:,.0f} Hz", fill=(240, 220, 160), font=small)
            # A bar for the level.
            d.rectangle([24, 96, 24 + 300, 112], outline=(90, 94, 110))
            d.rectangle([24, 96, 24 + 300 * max(gain, 0.0), 112], fill=(240, 200, 120))
        ffmpeg.stdin.write(img.tobytes())
    ffmpeg.stdin.close()
    ffmpeg.wait()


if __name__ == "__main__":
    main()
