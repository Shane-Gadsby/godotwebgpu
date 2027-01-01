from PIL import Image, ImageDraw, ImageFont

S = "/tmp/claude-1000/s/850480888627/scratchpad/w1102/out"
G = "/tmp/claude-1000/s/261321234883/scratchpad/aaa-image/aa_out"
F = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 20)
cols = [
    ("Unreal reference", S + "/aa_ue", "ref"),
    ("Unreal TSR 100%", S + "/aa_ue", "tsr100"),
    ("Unreal TSR 73%", S + "/aa_ue", "tsr73"),
    ("Godot reference", G, "ref"),
    ("Godot FSR 2", G, "fsr2_100"),
    ("Godot FSR 2, 2x history", G, "fsr2_ss2"),
]
crops = [(1180, 120), (430, 420), (1180, 540)]
for kind, name in (("s0", "still"), ("p2", "pan")):
    im = Image.new("RGB", (3 * 488, 2 * (30 + 3 * 328)), (25, 25, 25))
    d = ImageDraw.Draw(im)
    for i, (t, dr, m) in enumerate(cols):
        x = (i % 3) * 488
        y = (i // 3) * (30 + 3 * 328)
        d.text((x + 6, y + 4), t, fill=(255, 255, 255), font=F)
        src = Image.open(f"{dr}/torture_{m}_{kind}.png").convert("RGB")
        for r, (cx, cy) in enumerate(crops):
            im.paste(src.crop((cx, cy, cx + 240, cy + 160)).resize((480, 320), Image.NEAREST), (x, y + 30 + r * 328))
    im.save(f"{S}/look/aa_{name}_close.png")
