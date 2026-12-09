#!/usr/bin/env python3
"""Sampled-texture budget of the Forward+ scene fragment stage on WebGPU (webgpu_notes/TASKS.md §4.122, board task 153).

    python3 webgpu_tests/converter_smoke/texture_budget.py <smoke run dir>/wgsl [--min-material N]

Chrome on desktop reports exactly 48 sampled textures per stage, and RendererCompositorRD only picks Forward+ with 48.
The scene fragment stage spends them on three things:

- fixed textures: the renderer's own (shadow atlases, decals, LUTs, SSR/SSIL/AO buffers, ...);
- array elements: `expand_binding_arrays` (drivers/webgpu/spirv_opt_passes.cpp) gives a texture array one binding per
  element only if the whole array fits in what is left (VoxelGI's 8, the lightmaps' 16); otherwise the array falls back
  to element 0, so a scene with a second VoxelGI or lightmap texture loses it, quietly;
- the material's own textures (set 2), which are in the same module when the material's shader is compiled, so they
  count before the arrays do.

The converter_smoke corpus has no material textures, so for each colour variant this prints the fixed count, the
expanded array elements and the material textures a material may use before an array falls back ("headroom"), and with
the native-only scene features (atmosphere 39/45, cloud shadow 41, weather mask 44, shadow clipmap 46) added. It fails
when a variant's headroom with every feature added is under --min-material (default 8: albedo, normal, ORM, emission
and a detail layer with room to spare).
"""

import argparse
import re
import sys
from pathlib import Path

LIMIT = 48
# Binding names of the scene textures each native-only feature adds (scene_forward_clustered_inc.glsl).
# A feature already compiled into a variant is counted among its fixed textures, not added again.
FEATURE_TEXTURES = {
    "atmosphere_aerial_texture": "atmosphere (aerial perspective)",
    "atmosphere_aerial_moon_texture": "atmosphere (the moon's volume)",
    "cloud_shadow_texture": "volumetric clouds (cloud shadow)",
    "weather_mask_texture": "weather (wetness mask)",
    "shadow_clipmap_depth_texture": "shadow clipmaps",
}
TEXTURE_RE = re.compile(r"^@group\((\d+)\) @binding\((\d+)\) var (\w+)\s*:\s*(texture\w*)", re.M)
ELEMENT_RE = re.compile(r"^(\w+?)_(\d+)$")


def classify(wgsl_text):
    fixed, arrays = [], {}
    for _group, _binding, name, _kind in TEXTURE_RE.findall(wgsl_text):
        m = ELEMENT_RE.match(name)
        if m and m.group(1).endswith("_textures"):
            arrays.setdefault(m.group(1), []).append(name)
        else:
            fixed.append(name)
    return fixed, arrays


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("wgsl_dir")
    ap.add_argument("--min-material", type=int, default=8)
    args = ap.parse_args()

    files = sorted(Path(args.wgsl_dir).glob("*scene_forward_clustered.glsl_color*_frag.wgsl"))
    if not files:
        print(f"FAIL -- no Forward+ colour fragment variants in {args.wgsl_dir}")
        return 1
    worst = None
    print(f"{'variant':34} fixed arrays  headroom  +features")
    for f in files:
        fixed, arrays = classify(f.read_text())
        elements = sum(len(v) for v in arrays.values())
        # The arrays expand only into what the material leaves, so the headroom before one falls back:
        headroom = LIMIT - len(fixed) - elements
        with_features = headroom - sum(1 for name in FEATURE_TEXTURES if name not in fixed)
        variant = f.name.split(".glsl_")[1].removesuffix("_frag.wgsl")
        desc = ",".join(f"{k.removesuffix('_textures')}:{len(v)}" for k, v in sorted(arrays.items()))
        print(f"{variant:34} {len(fixed):5} {elements:6}  {headroom:8}  {with_features:9}   ({desc})")
        if worst is None or with_features < worst[1]:
            worst = (variant, with_features)
    print(f"tightest with every feature: {worst[0]}, {worst[1]} material textures before an array falls back")
    if worst[1] < args.min_material:
        print(f"FAIL -- under the {args.min_material} material textures --min-material asks for")
        return 1
    print("OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
