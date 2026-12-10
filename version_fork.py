"""Godot WebGPU's mark on Godot's version string.

Every build of this fork carries ".webgpu" in its version, after the status: 4.8.stable.webgpu, as a C# build of Godot
carries ".mono". The editor looks for export templates in export_templates/<that string>, so this fork's templates
install apart from official Godot's of the same version, and an official editor never picks up ours (or ours theirs).

It goes into Godot's module_config (methods.get_version_info()), which is what GODOT_VERSION_FULL_CONFIG, the templates
folder and version.txt in a .tpz are made of. Not into env.module_version_string: that also renames every binary
(godot.linuxbsd.editor.x86_64.mono), which every script and test here would have to follow.

Run as a script, it prints the full version (4.8.stable.webgpu): the build scripts and workflows name builds/<version>,
export_templates/<version> and the release assets with it, so nothing spells the version out by hand.
"""

import os
import sys

module_config = ".webgpu"


def full_config(version_py: str = "") -> str:
    """<major>.<minor>[.<patch>].<status>.webgpu, as GODOT_VERSION_FULL_CONFIG spells it (patch only when not 0).

    Honours GODOT_VERSION_STATUS as methods.get_version_info() does."""
    ns: dict[str, object] = {}
    path = version_py or os.path.join(os.path.dirname(os.path.abspath(__file__)), "version.py")
    with open(path, encoding="utf-8") as f:
        exec(f.read(), ns)
    parts = [str(ns["major"]), str(ns["minor"])]
    if ns.get("patch"):
        parts.append(str(ns["patch"]))
    status = os.getenv("GODOT_VERSION_STATUS") or str(ns["status"])
    return ".".join(parts) + "." + status + str(ns.get("module_config", "")) + module_config


if __name__ == "__main__":
    print(full_config(sys.argv[1] if len(sys.argv) > 1 else ""))
