#!/usr/bin/env python3
"""Compares the shader packs of the html_shader_bake exports (see run.sh).

  check_packs.py <never.pck> <always.pck> <auto.pck> <control.pck>

never: html_ui/export/bake_shaders = 2 (the module adds nothing), always: = 1, auto: = 0 on the project that uses HtmlView, control:
= 0 on a project that does not. The painter's shaders are bake entries of their own (the canvas shader's cache files), so:
  * always holds every entry of never with the same bytes, and more;
  * auto holds the same entries as always (the project uses HtmlView);
  * control holds the same entries as never (the gate leaves a project without HtmlView alone).
Prints the entries always adds. MUTATE=1 hands never as the always pack: the check must fail (it proves the check can).
"""

import importlib.util
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("compare", os.path.join(HERE, "..", "bake_key", "compare.py"))
compare = importlib.util.module_from_spec(spec)
spec.loader.exec_module(compare)


def main():
    never_p, always_p, auto_p, control_p = sys.argv[1:5]
    if os.environ.get("MUTATE") == "1":
        always_p = never_p
    never, always, auto, control = (compare.pack_entries(p) for p in (never_p, always_p, auto_p, control_p))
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
    if set(auto) != set(always):
        failures.append(f"auto (a project that uses HtmlView) differs from always: {len(set(auto) ^ set(always))} entries")
    if set(control) != set(never):
        failures.append(f"control (no HtmlView) differs from never: {len(set(control) ^ set(never))} entries")
    print(f"never {len(never)} entries, always {len(always)}, auto {len(auto)}, control {len(control)}; always adds {len(added)}:")
    for name in added:
        print("  +", name)
    if failures:
        for f in failures:
            print("FAIL --", f)
        return 1
    print("PASS -- the painter's shaders are in the bake of a project that uses HtmlView, and not in one that does not")
    return 0


sys.exit(main())
