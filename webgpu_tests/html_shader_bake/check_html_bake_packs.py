#!/usr/bin/env python3
"""Compares the shader packs of the html_shader_bake exports (see run.sh).

  check_html_bake_packs.py <never.pck> <always.pck> <auto.pck> <auto3d.pck> <control.pck>

never: html_ui/export/bake_shaders = 2 (the module adds nothing), always: = 1, auto: = 0 on the project that uses HtmlView, control:
= 0 on a project that does not, auto3d: = 0 on a project that names HtmlView3D. The painter's shaders are bake entries of their own (the
canvas shader's cache files), and HtmlView3D's four spatial ones are the scene shader's (and its blit, task 770, a texture_blit shader, is
the texture blit shader's: it is only made for a project that names HtmlView3D, so it counts with the 3D quad's), so:
  * always holds every entry of never with the same bytes, and more;
  * auto holds the entries of always but the scene shader's four and the blit's (the project uses HtmlView and not HtmlView3D);
  * auto3d holds the same entries as always;
  * control holds the same entries as never (the gate leaves a project without HtmlView alone).
Prints the entries always adds. MUTATE=1 hands never as the always pack: the check must fail (it proves the check can).
"""

import os
import runpy
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
# The bake key check's pack reader.
_pack_entries = runpy.run_path(os.path.join(HERE, "..", "bake_key", "compare.py"))["pack_entries"]


def pack_entries(path):
    # Not a baked shader: the listing of what the deferred extras hold (task 800), which differs with the bake.
    return {n: h for n, h in _pack_entries(path).items() if not n.endswith("/extras_index.bin")}


def main():
    never_p, always_p, auto_p, auto3d_p, control_p = sys.argv[1:6]
    if os.environ.get("MUTATE") == "1":
        always_p = never_p
    never, always, auto, auto3d, control = (pack_entries(p) for p in (never_p, always_p, auto_p, auto3d_p, control_p))
    failures = []
    added = sorted(set(always) - set(never))
    if not added:
        failures.append("always adds no shader to what never bakes: the painter's shaders are not in the bake")
    changed = sorted(n for n in set(never) & set(always) if never[n] != always[n])
    if changed:
        failures.append(f"{len(changed)} entries differ between never and always: {changed[:3]}")
    missing = sorted(set(never) - set(always))
    if missing:
        failures.append(f"always lacks {len(missing)} entries that never has: {missing[:3]}")
    scene = {n for n in added if "/SceneForwardClusteredShaderRD/" in n or "/SceneForwardMobileShaderRD/" in n}
    if len(scene) != 4:
        failures.append(f"always adds {len(scene)} scene shader entries, not HtmlView3D's four")
    quad = scene | {n for n in added if "/TexBlitShaderRD/" in n}
    if set(auto) != set(always) - quad:
        failures.append(
            f"auto (a project that uses HtmlView) differs from always without the 3D quad's shaders: {len(set(auto) ^ (set(always) - quad))} entries"
        )
    if set(auto3d) != set(always):
        failures.append(
            f"auto3d (a project that names HtmlView3D) differs from always: {len(set(auto3d) ^ set(always))} entries"
        )
    if set(control) != set(never):
        failures.append(f"control (no HtmlView) differs from never: {len(set(control) ^ set(never))} entries")
    print(
        f"never {len(never)} entries, always {len(always)}, auto {len(auto)}, auto3d {len(auto3d)}, control {len(control)}; always adds {len(added)}:"
    )
    for name in added:
        print("  +", name)
    if failures:
        for f in failures:
            print("FAIL --", f)
        return 1
    print(
        "PASS -- the painter's shaders are in the bake of a project that uses HtmlView (the 3D quad's only when it names HtmlView3D), and not in one that does not"
    )
    return 0


sys.exit(main())
