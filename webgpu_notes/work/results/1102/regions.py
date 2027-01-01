import numpy as np
from PIL import Image

S = "/tmp/claude-1000/s/850480888627/scratchpad/w1102/out/aa_ue"
G = "/tmp/claude-1000/s/261321234883/scratchpad/aaa-image/aa_out"
R = {
    "bush": (290, 300, 520, 560),
    "wires": (715, 50, 850, 430),
    "fence": (975, 485, 850, 590),
    "sphere": (970, 600, 285, 290),
}
for d, m, n in (
    (S, "tsr100", "Unreal TSR 100"),
    (S, "tsr73", "Unreal TSR 73"),
    (S, "taa", "Unreal TAA"),
    (S, "none", "Unreal none (MRQ)"),
    (G, "fsr2_100", "Godot FSR2 100"),
    (G, "fsr2_ss2", "Godot FSR2 2x hist"),
    (G, "taa", "Godot TAA"),
):
    st = np.stack([
        np.asarray(Image.open(f"{d}/torture_{m}_s{i}.png").convert("RGB"), np.float32) @ [0.299, 0.587, 0.114]
        for i in range(5)
    ]).std(0)
    print(f"{n:20s}", "  ".join(f"{k} {st[y : y + h, x : x + w].mean():.2f}" for k, (x, y, w, h) in R.items()))
