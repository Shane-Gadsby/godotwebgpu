#!/usr/bin/env python3
"""Reads the agent guides and writes a Godot project that checks them.

Usage: extract.py <guides dir> <project dir> <engine root>
Writes: <project>/blocks/<guide>_<n>.gd     every ```gdscript check block, to be run
        <project>/names.txt                 kind<TAB>name<TAB>guide: every API name the guides mention
        <project>/defaults.txt              target<TAB>property<TAB>value<TAB>guide, from ```defaults blocks
Export options are checked here, against the engine source, because the editor script cannot ask a preset for them.
"""

import os
import re
import sys

guides_dir, project, root = sys.argv[1:4]
os.makedirs(project + "/blocks", exist_ok=True)
names, defaults, errors = [], [], []

# Plain Variant types and singletons that are not in ClassDB as instantiable classes.
VARIANT_TYPES = set(
    """Vector2 Vector2i Vector3 Vector3i Vector4 Color Rect2 AABB Basis Transform2D Transform3D Quaternion
Plane NodePath StringName String Array Dictionary Callable Signal Object PackedVector2Array PackedVector3Array PackedFloat32Array
PackedInt32Array PackedByteArray PackedStringArray PackedColorArray Image""".split()
)
FILE_EXTENSIONS = set("xml md gd rst cpp h mjs sh py js html json pck txt zip tscn tres css".split())
EXPORT_ONLY = {"rendering/occlusion_culling"}
SETTING_ROOTS = ("rendering/", "audio/", "physics/", "display/", "application/", "gui/", "debug/")
EXPORT_ROOTS = (
    "variant/",
    "html/",
    "shader_baker/",
    "threads/",
    "vram_texture_compression/",
    "progressive_web_app/",
    "loading_screen/",
    "custom_template/",
)

export_source = ""
for sub in ("platform/web/export", "editor/export", "editor/shader"):
    d = os.path.join(root, sub)
    if os.path.isdir(d):
        for src in os.listdir(d):
            if src.endswith((".cpp", ".h")):
                export_source += open(os.path.join(d, src), errors="ignore").read()

# The rendering and web guides; check_engine_guides.sh checks the others.
OWN_GUIDES = {"Web-Export", "2D-Lighting", "Water-Terrain-Weather", "Rendering-Differences", "Texture-Streaming"}

for fname in sorted(os.listdir(guides_dir)):
    if not fname.endswith("-Agent-Guide.md") or fname[: -len("-Agent-Guide.md")] not in OWN_GUIDES:
        continue
    text = open(os.path.join(guides_dir, fname)).read()
    guide = fname[: -len("-Agent-Guide.md")]
    n = 0
    # Fenced blocks first, then the prose with the blocks cut out.
    for m in re.finditer(r"```(\w+)([^\n]*)\n(.*?)```", text, re.S):
        lang, info, body = m.group(1), m.group(2), m.group(3)
        if lang == "gdscript" and "check" in info.split():
            n += 1
            open(f"{project}/blocks/{guide}_{n:02d}.gd", "w").write(body)
        elif lang == "exportdefaults":
            for line in body.splitlines():
                line = line.split("#")[0].strip()
                if not line:
                    continue
                key, _, value = line.partition(" = ")
                pat = r'"' + re.escape(key) + r'"[^\n]*?\),\s*(true|false|-?\d+)\s*(?:,\s*(?:true|false))?\)\)\s*;'
                found = re.search(pat, export_source)
                if not found:
                    errors.append(f"{guide}: export option {key} has no simple default in the export plugin source")
                elif found.group(1) != value.strip():
                    errors.append(
                        f"{guide}: export option {key} defaults to {found.group(1)}, the guide says {value.strip()}"
                    )
        elif lang == "defaults":
            for line in body.splitlines():
                line = line.split("#")[0].strip()
                if not line:
                    continue
                target, _, value = line.partition(" = ")
                cls, _, prop = target.partition(".")
                if "/" in target:
                    prop = ""
                if not prop:
                    # A project setting: "rendering/2d/gi/cascades = 5"
                    cls, prop = "ProjectSettings", target
                defaults.append((cls, prop, value.strip(), guide))
    prose = re.sub(r"```.*?```", "", text, flags=re.S)
    api_section = re.search(r"^## [^\n]*API index[^\n]*\n.*?(?=^## |\Z)", prose, re.S | re.M)
    for tok in set(re.findall(r"`([^`\n]+)`", prose)):
        tok = tok.strip()
        t = re.sub(r"\(.*\)$", "", tok)  # Class.method() or Class.method(args)
        if t.rsplit(".", 1)[-1] in FILE_EXTENSIONS or t.endswith(".new"):
            continue
        if re.fullmatch(r"[A-Z][A-Za-z0-9]*\.[A-Za-z_][A-Za-z0-9_]*", t):
            names.append(("member", t, guide))
        elif t in EXPORT_ONLY:
            if f'"{t}"' not in export_source:
                errors.append(f"{guide}: export option {t} is not in the export plugin source")
        elif any(t.startswith(r) for r in SETTING_ROOTS) and re.fullmatch(r"[a-z0-9_/.]+", t) and not t.endswith("/"):
            names.append(("setting", t, guide))
        elif any(t.startswith(r) for r in EXPORT_ROOTS) and re.fullmatch(r"[a-z0-9_/]+", t) and not t.endswith("/"):
            if f'"{t}"' not in export_source:
                errors.append(f"{guide}: export option {t} is not in the export plugin source")
    if api_section:
        for tok in set(re.findall(r"`([A-Z][A-Za-z0-9]+)`", api_section.group(0))):
            names.append(("class", tok, guide))
    print(f"{guide}: {n} runnable block(s)")

with open(project + "/names.txt", "w") as f:
    for kind, name, guide in sorted(set(names)):
        f.write(f"{kind}\t{name}\t{guide}\n")
with open(project + "/defaults.txt", "w") as f:
    for row in defaults:
        f.write("\t".join(row) + "\n")
open(project + "/project.godot", "w").write('config_version=5\n[application]\nconfig/name="agent-guide-check"\n')
for e in errors:
    print("FAIL " + e)
sys.exit(1 if errors else 0)
