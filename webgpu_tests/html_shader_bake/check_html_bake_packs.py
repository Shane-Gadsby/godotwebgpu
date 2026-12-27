#!/usr/bin/env python3
"""Compares the shader packs of the html_shader_bake exports (see run.sh).

  check_html_bake_packs.py <never.pck> <always.pck> <auto.pck> <auto3d.pck> <control.pck>

never: html_ui/export/bake_shaders = 2 (the module adds nothing), always: = 1, auto: = 0 on the project that uses HtmlView, control:
= 0 on a project that does not, auto3d: = 0 on a project that names HtmlView3D. The painter's shaders are bake entries of their own (the
canvas shader's cache files), and HtmlView3D's four spatial ones are the scene shader's (and its blit, task 770, a texture_blit shader, is
the texture blit shader's: it is only made for a project that names HtmlView3D, so it counts with the 3D quad's), so:
  * entries are those of the startup pack and of the deferred extras beside it (task 800), since the baker's scan (task 791) sends the
    scene shaders of a project it takes for 2D (no class named ...3D) to the extras;
  * always holds every entry of never with the same bytes, and more; its four scene shaders are in the extras (the project is 2D);
  * auto holds the entries of always but the scene shader's four, the blit's (the project uses HtmlView and not HtmlView3D) and the
    five -godot-effect shaders' (canvas shaders, baked only for the effects a file names, task 818);
  * auto3d holds the entries of always but four effects' (it names glow), the four scene shaders in the startup pack (it names
    HtmlView3D in code, which the scan counts);
  * control holds the same entries as never (the gate leaves a project without HtmlView alone).
Prints the entries always adds. MUTATE=1 hands never as the always pack: the check must fail (it proves the check can).
"""

import os
import runpy
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
# The bake key check's pack reader.
_pack_entries = runpy.run_path(os.path.join(HERE, "..", "bake_key", "compare.py"))["pack_entries"]


def pack_entries(path):
    # Not a baked shader: the listing of what the deferred extras hold (task 800), which differs with the bake.
    return {n: h for n, h in _pack_entries(path).items() if not n.endswith("/extras_index.bin")}


def extras_entries(pack):
    """Names in the deferred shader extras beside a startup pack (<name>.shaders.pck -> <name>.shaders_extra.bin), as the pack names them.

    The extras archive (ShaderRD::build_shader_cache_extras) is "GDSX", a u32 version, a u32 count, then per file a u32 path length, the
    path, a u64 offset and a u64 size. Its paths are relative to the shader cache folder, the pack's have the folder in front.
    """
    path = pack[: -len(".pck")] + "_extra.bin"
    if not os.path.exists(path):
        return set()
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"GDSX":
        sys.exit(f"FAIL -- {path} is not a shader extras archive")
    (count,) = struct.unpack_from("<I", data, 8)
    offset = 12
    names = set()
    for _ in range(count):
        (length,) = struct.unpack_from("<I", data, offset)
        offset += 4
        names.add(".godot/shader_cache/" + data[offset : offset + length].decode())
        offset += length + 16
    return names


def main():
    never_p, always_p, auto_p, auto3d_p, control_p = sys.argv[1:6]
    if os.environ.get("MUTATE") == "1":
        always_p = never_p
    packs = (never_p, always_p, auto_p, auto3d_p, control_p)
    never, always, auto, auto3d, control = (pack_entries(p) for p in packs)
    # Everything a variant bakes: the startup pack and the deferred extras (task 800), which a page fetches when it first needs a shader in them.
    n_all, al_all, au_all, a3_all, co_all = (
        set(e) | extras_entries(p) for e, p in zip((never, always, auto, auto3d, control), packs)
    )
    failures = []
    added = sorted(al_all - n_all)
    if not added:
        failures.append("always adds no shader to what never bakes: the painter's shaders are not in the bake")
    changed = sorted(n for n in set(never) & set(always) if never[n] != always[n])
    if changed:
        failures.append(f"{len(changed)} entries differ between never and always: {changed[:3]}")
    missing = sorted(n_all - al_all)
    if missing:
        failures.append(f"always lacks {len(missing)} entries that never has: {missing[:3]}")
    scene = {n for n in added if "/SceneForwardClusteredShaderRD/" in n or "/SceneForwardMobileShaderRD/" in n}
    # An entry is a shader's group of a version: the four versions come in the base group and the advanced one (task 800 sends that to the
    # extras unless the project uses a feature that needs it), so the check counts versions (the cache file's name).
    versions = {n.rsplit("/", 1)[1] for n in scene}
    if len(versions) != 4:
        failures.append(
            f"always adds {len(versions)} scene shader versions ({len(scene)} entries), not HtmlView3D's four"
        )
    # always is on a project the baker's scan takes for 2D (no class named ...3D): its scene shaders are deferred to the extras, not dropped
    # (task 791). auto3d names HtmlView3D in code, which the scan counts as 3D, so its four versions are in the startup pack.
    in_startup = sorted(scene & set(always))
    if in_startup:
        failures.append(
            f"always (a 2D project) has {len(in_startup)} of HtmlView3D's scene shaders in the startup pack, not the extras"
        )
    startup_versions = {n.rsplit("/", 1)[1] for n in scene & set(auto3d)}
    if startup_versions != versions:
        failures.append(
            f"auto3d (a project that names HtmlView3D) has {len(startup_versions)} of HtmlView3D's {len(versions)} scene shader versions in the startup pack"
        )
    quad = scene | {n for n in added if "/TexBlitShaderRD/" in n}
    # A -godot-effect shader is baked only for an effect a project file names (task 818), one canvas shader each. The auto
    # project names none of the five, the auto3d one names glow (run.sh).
    effects = al_all - quad - au_all
    if len(effects) != 5 or not all("/CanvasShaderRD/" in n for n in effects) or au_all - (al_all - quad):
        failures.append(
            "auto (a project that uses HtmlView) should be always without the 3D quad's shaders and the five effects': "
            f"{len(effects)} canvas entries fewer expected 5, {len(au_all - (al_all - quad))} extra"
        )
    unnamed = al_all - a3_all
    if len(unnamed) != 4 or not unnamed <= effects or a3_all - al_all:
        failures.append(
            "auto3d (a project that names HtmlView3D and the glow effect) should be always without the four other effects': "
            f"{len(unnamed)} entries fewer (expected 4), {len(a3_all - al_all)} extra"
        )
    if co_all != n_all:
        failures.append(f"control (no HtmlView) differs from never: {len(co_all ^ n_all)} entries")
    print(
        f"never {len(n_all)} entries, always {len(al_all)}, auto {len(au_all)}, auto3d {len(a3_all)}, control {len(co_all)} (startup pack and extras); always adds {len(added)}:"
    )
    for name in added:
        print("  +", name)
    if failures:
        for f in failures:
            print("FAIL --", f)
        return 1
    print(
        "PASS -- the painter's shaders are in the bake of a project that uses HtmlView (the 3D quad's only when it names HtmlView3D, "
        "an effect's only when it names the effect), and not in one that does not"
    )
    return 0


sys.exit(main())
