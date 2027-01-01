"""Turns the captures into metric folders, sheets and videos. usage: post.py <scratch> <aa|dof|mb>"""

import glob
import os
import shutil
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

S, what = sys.argv[1], sys.argv[2]
OUT = S + "/out"
LOOK = OUT + "/look"
os.makedirs(LOOK, exist_ok=True)
GODOT_AA = "/tmp/claude-1000/s/261321234883/scratchpad/aaa-image/aa_out"
FONT = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 22)


def frames(job):
    return sorted(glob.glob(f"{OUT}/unreal/{job}/f.*.png"))


def sheet(path, cols, crops, size=(300, 300), zoom=2, rowlabels=None):
    """cols: [(title, PIL image)], crops: [(x, y, w, h)]. Nearest-neighbour zoom."""
    cw = [c[2] * zoom for c in crops]
    ch = [c[3] * zoom for c in crops]
    W = len(cols) * (max(cw) + 8)
    H = 36 + sum(h + 34 for h in ch)
    im = Image.new("RGB", (W, H), (25, 25, 25))
    d = ImageDraw.Draw(im)
    for i, (t, src) in enumerate(cols):
        d.text((i * (max(cw) + 8) + 6, 6), t, fill=(255, 255, 255), font=FONT)
    y = 36
    for r, (x, yy, w, h) in enumerate(crops):
        if rowlabels:
            d.text((6, y + 4), rowlabels[r], fill=(255, 220, 120), font=FONT)
        for i, (t, src) in enumerate(cols):
            im.paste(
                src.crop((x, yy, x + w, yy + h)).resize((w * zoom, h * zoom), Image.NEAREST),
                (i * (max(cw) + 8), y + 32),
            )
        y += h * zoom + 34
    im.save(path)


def rgb(p):
    return Image.open(p).convert("RGB")


if what == "aa":
    D = OUT + "/aa_ue"
    shutil.rmtree(D, ignore_errors=True)
    os.makedirs(D)
    r = frames("aa_ref")
    assert len(r) == 9, len(r)
    shutil.copy(r[0], D + "/torture_ref_s0.png")
    for i in range(4):
        shutil.copy(r[1 + i], f"{D}/torture_ref_p{i}.png")
        shutil.copy(r[5 + i], f"{D}/torture_ref_g{i}.png")
    modes = []
    for job in ("aa_none", "aa_fxaa", "aa_taa", "aa_tsr73", "aa_tsr100"):
        f = frames(job)
        if len(f) != 181:
            print("skip", job, len(f))
            continue
        m = job[3:]
        modes.append(m)
        for i in range(5):
            shutil.copy(f[48 + i], f"{D}/torture_{m}_s{i}.png")
        for i in range(4):
            shutil.copy(f[93 + i], f"{D}/torture_{m}_p{i}.png")
            shutil.copy(f[177 + i], f"{D}/torture_{m}_g{i}.png")
    crops = [(960, 190, 300, 300), (330, 380, 300, 300), (1180, 520, 300, 300)]
    for kind, label in (("s0", "static"), ("p2", "pan"), ("g2", "ghost")):
        cols = [
            ("Unreal " + n, rgb(f"{D}/torture_{m}_{kind}.png"))
            for m, n in (
                ("ref", "reference"),
                ("tsr100", "TSR 100%"),
                ("tsr73", "TSR 73%"),
                ("taa", "TAA"),
                ("fxaa", "FXAA"),
            )
            if m == "ref" or m in modes
        ]
        cols += [
            ("Godot " + n, rgb(f"{GODOT_AA}/torture_{m}_{kind}.png"))
            for m, n in (
                ("ref", "reference"),
                ("fsr2_100", "FSR 2 100%"),
                ("fsr2_ss2", "FSR 2, 2x history"),
                ("taa", "TAA"),
            )
        ]
        sheet(f"{LOOK}/aa_{label}.png", cols, crops)
    # Flicker: frame to frame change on the still camera, x8.
    cols = []
    for title, d, m in [
        ("Unreal TSR 100%", D, "tsr100"),
        ("Unreal TSR 73%", D, "tsr73"),
        ("Unreal TAA", D, "taa"),
        ("Godot FSR 2 100%", GODOT_AA, "fsr2_100"),
        ("Godot FSR 2, 2x history", GODOT_AA, "fsr2_ss2"),
        ("Godot TAA", GODOT_AA, "taa"),
    ]:
        if not os.path.exists(f"{d}/torture_{m}_s0.png"):
            continue
        st = np.stack([
            np.asarray(rgb(f"{d}/torture_{m}_s{i}.png"), np.float32) @ [0.299, 0.587, 0.114] for i in range(5)
        ])
        cols.append((title, Image.fromarray(np.clip(st.std(0) * 8, 0, 255).astype(np.uint8)).convert("RGB")))
    W = 640
    im = Image.new("RGB", (W * 3 + 16, (360 + 32) * 2), (25, 25, 25))
    d = ImageDraw.Draw(im)
    for i, (t, c) in enumerate(cols):
        x, y = (i % 3) * (W + 8), (i // 3) * 392
        d.text((x + 6, y + 4), t, fill=(255, 255, 255), font=FONT)
        im.paste(c.resize((W, 360), Image.BOX), (x, y + 32))
    im.save(f"{LOOK}/aa_flicker.png")
    print(
        subprocess.run(
            [sys.executable, "/home/schme16/.claude/lead-notes-godotwebgpu/aaa-image/scripts/aa_metrics.py", D],
            capture_output=True,
            text=True,
        )
    )


def srgb8(lin):
    x = np.clip(lin, 0, 1)
    x = np.where(x <= 0.0031308, x * 12.92, 1.055 * np.power(x, 1 / 2.4) - 0.055)
    return Image.fromarray((x * 255 + 0.5).astype(np.uint8))


def mean_half(pattern):
    acc = None
    n = 0
    for p in sorted(glob.glob(pattern)):
        a = np.fromfile(p, np.float16).reshape(1080, 1920, 3).astype(np.float32)
        a = np.minimum(a, 1000.0)
        acc = a if acc is None else acc + a
        n += 1
    return acc / n, n


if what == "dof":
    for tag, job in (("f14", "dof14"), ("f40", "dof4")):
        ref, n = mean_half(f"{OUT}/gd_dof/ref_{tag}_*.half")
        print(tag, "reference samples", n)
        refim = srgb8(ref)
        refim.save(f"{OUT}/gd_dof/{tag}_ref.png")
        unreal = rgb(frames(job)[-1])
        cols = [
            ("Godot default", rgb(f"{OUT}/gd_dof/{tag}_default.png")),
            ("Godot circle, high", rgb(f"{OUT}/gd_dof/{tag}_circle_high.png")),
            ("Unreal 5.9", unreal),
            ("Lens (128 views)", refim),
        ]
        name = "f/1.4" if tag == "f14" else "f/4"
        sheet(f"{LOOK}/dof_{tag}_bokeh.png", cols, [(350, 130, 360, 260), (0, 0, 220, 180), (1700, 450, 220, 180)])
        sheet(f"{LOOK}/dof_{tag}_edges.png", cols, [(690, 540, 320, 320), (1080, 500, 320, 320), (1480, 660, 320, 320)])
        full = Image.new("RGB", (1928, 1152), (25, 25, 25))
        d = ImageDraw.Draw(full)
        for i, (t, c) in enumerate(cols):
            x, y = (i % 2) * 968, (i // 2) * 576
            d.text((x + 6, y + 6), f"{t}, {name}", fill=(255, 255, 255), font=FONT)
            full.paste(c.resize((960, 540), Image.BOX), (x, y + 36))
        full.save(f"{LOOK}/dof_{tag}_full.png")
        for i, (t, c) in enumerate(cols[:3]):
            a = np.asarray(c, np.float32)
            b = np.asarray(refim, np.float32)
            print(
                f"{tag} {t:20s} PSNR against the lens reference {10 * np.log10(255**2 / ((a - b) ** 2).mean()):.2f}  mean abs {np.abs(a - b).mean():.2f}"
            )

if what == "mb":
    for shot in ("fan", "pan"):
        ref, n = mean_half(f"{OUT}/gd_mb/ref_{shot}_*.half")
        print(shot, "godot reference subframes", n)
        gref = srgb8(ref)
        gref.save(f"{OUT}/gd_mb/{shot}_ref.png")
        u = frames(shot + "_rt")
        uref = frames(shot + "_ref")
        assert len(u) == 60 and len(uref) == 60, (len(u), len(uref))
        cols = [
            ("Godot default", rgb(f"{OUT}/gd_mb/{shot}_default_30.png")),
            ("Godot high", rgb(f"{OUT}/gd_mb/{shot}_high_30.png")),
            ("Godot reference", gref),
            ("Unreal", rgb(u[30])),
            ("Unreal reference", rgb(uref[30])),
        ]
        crops = (
            [(560, 200, 420, 340), (640, 400, 420, 340)]
            if shot == "fan"
            else [(520, 250, 420, 340), (900, 560, 420, 340)]
        )
        sheet(f"{LOOK}/mb_{shot}.png", cols, crops, zoom=1)
        for label, a, b in (
            ("godot default", cols[0][1], gref),
            ("godot high", cols[1][1], gref),
            ("unreal", cols[3][1], cols[4][1]),
        ):
            a = np.asarray(a, np.float32)
            b = np.asarray(b, np.float32)
            move = np.abs(a - b).max(2) > 2
            print(
                f"{shot} {label:14s} PSNR {10 * np.log10(255**2 / ((a - b) ** 2).mean()):.2f} mean abs {np.abs(a - b).mean():.3f}"
            )
        tmp = f"{OUT}/vid_{shot}"
        shutil.rmtree(tmp, ignore_errors=True)
        os.makedirs(tmp)
        for i in range(60):
            im = Image.new("RGB", (1928, 576), (25, 25, 25))
            d = ImageDraw.Draw(im)
            d.text((6, 6), "Godot (default quality)", fill=(255, 255, 255), font=FONT)
            d.text((974, 6), "Unreal 5.9", fill=(255, 255, 255), font=FONT)
            im.paste(rgb(f"{OUT}/gd_mb/{shot}_default_{i:02d}.png").resize((960, 540), Image.BOX), (0, 36))
            im.paste(rgb(u[i]).resize((960, 540), Image.BOX), (968, 36))
            im.save(f"{tmp}/{i:03d}.png")
        # One second at 60 fps played three times, then the same at quarter speed.
        subprocess.run(
            [
                "ffmpeg",
                "-v",
                "error",
                "-y",
                "-stream_loop",
                "2",
                "-framerate",
                "60",
                "-i",
                f"{tmp}/%03d.png",
                "-framerate",
                "15",
                "-i",
                f"{tmp}/%03d.png",
                "-filter_complex",
                "[0:v]fps=60[a];[1:v]fps=60[b];[a][b]concat=n=2:v=1[v]",
                "-map",
                "[v]",
                "-c:v",
                "libx264",
                "-crf",
                "18",
                "-pix_fmt",
                "yuv420p",
                f"{LOOK}/mb_{shot}.mp4",
            ],
            check=True,
        )
