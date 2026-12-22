#!/usr/bin/env python3
"""Writes the code blocks of the engine agent guides into a scratch project, and their checked lists into guides.json.

Block kinds, by the text after the language on the opening fence:
  ```gdscript res://run/name.gd   saved at that path and run with `-s` (must be an `extends SceneTree` script; exit status 1 or
                                  a SCRIPT ERROR fails). `gdb` blocks work the same with a .gdb path.
  ```gdscript res://other/x.gd    saved at that path only (a helper the run scripts load).
  ```gdscript check               a complete script; it must load and `reload()` without an error (names, types, parse).
  ```gdb check                    the same, as braced GDScript (saved as .gdb).
Lists (a marker line, then lines until the first blank line):
  <!-- check:api -->       each line: `Class` `member` `member` ...  The class and every member must exist in ClassDB
                          (method, property, signal, constant or enum value, inherited ones included).
  <!-- check:settings -->  each line: `setting/path` = `default`  The setting must exist with that default value.
  <!-- check:source -->    each line: `path/in/the/repo` `text` `text` ...  The file must exist and contain every text
                          (for names that live only in C++ source, such as import options).
"""

import json
import re
import sys
from pathlib import Path
from typing import Any

REPO = Path(__file__).resolve().parents[3]
FENCE = re.compile(r"^```(gdscript|gdb)[ \t]+(res://\S+|check)\n(.*?)^```$", re.M | re.S)


def main() -> int:
    guides = [Path(p) for p in sys.argv[2:]]
    project = Path(sys.argv[1])
    project.mkdir(parents=True, exist_ok=True)
    data: dict[str, list[Any]] = {"api": [], "settings": [], "check": [], "run": [], "guides": []}
    problems = []
    for guide in guides:
        text = guide.read_text(encoding="utf-8")
        slug = re.sub(r"[^a-z0-9]+", "_", guide.stem.lower()).strip("_")
        data["guides"].append(guide.name)
        count = 0
        for lang, target, body in FENCE.findall(text):
            if target == "check":
                count += 1
                rel = f"check/{slug}_{count:02d}.{'gdb' if lang == 'gdb' else 'gd'}"
                data["check"].append([guide.name, rel])
            else:
                rel = target[len("res://") :]
                if rel.startswith("run/"):
                    data["run"].append([guide.name, rel])
            path = project / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(body, encoding="utf-8")
        for kind in ("api", "settings", "source"):
            matches = re.findall(rf"^<!-- check:{kind} -->\n(.*?)(?:\n\n|\Z)", text, re.M | re.S)
            if f"<!-- check:{kind} -->" in text and not matches:
                problems.append(f"{guide.name}: the check:{kind} list is empty")
            for block in matches:
                for line in block.splitlines():
                    if kind == "api":
                        data["api"].append([guide.name] + re.findall(r"`([^`]+)`", line))
                    elif kind == "source":
                        found = re.findall(r"`([^`]+)`", line)
                        source = REPO / found[0] if found else None
                        if source is None or not source.is_file():
                            problems.append(f"{guide.name}: no such file in the repo: {found[:1]}")
                            continue
                        content = source.read_text(encoding="utf-8", errors="replace")
                        for needle in found[1:]:
                            if needle not in content:
                                problems.append(f"{guide.name}: {found[0]} does not contain {needle!r}")
                    else:
                        found = re.findall(r"`([^`]+)`", line)
                        if len(found) != 2:
                            problems.append(f"{guide.name}: bad settings line {line!r}")
                        else:
                            data["settings"].append([guide.name] + found)
        if not any(g == guide.name for g, *_ in data["api"]):
            problems.append(f"{guide.name}: no check:api list, or its markers changed")
    if problems:
        print("\n".join(problems))
        return 1
    (project / "guides.json").write_text(json.dumps(data), encoding="utf-8")
    (project / "project.godot").write_text(
        'config_version=5\n\n[application]\n\nconfig/name="Engine agent guides"\n', encoding="utf-8"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
