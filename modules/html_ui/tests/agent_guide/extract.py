#!/usr/bin/env python3
"""Writes the code blocks of the agent guide that name a res:// file into a project, and its checked lists into guide.json."""

import json
import re
import sys
from pathlib import Path


def main() -> int:
    text = Path(sys.argv[1]).read_text(encoding="utf-8")
    project = Path(sys.argv[2])
    blocks = re.findall(r"^```\w+ res://(\S+)\n(.*?)^```$", text, re.M | re.S)
    for name, body in blocks:
        path = project / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(body, encoding="utf-8")

    lists = {}
    for kind in ("supported", "unsupported", "api"):
        match = re.search(rf"^<!-- check:{kind} -->\n(.*?)\n\n", text, re.M | re.S)
        if not match:
            sys.exit(f"The guide has no 'check:{kind}' list.")
        lists[kind] = match.group(1)
    data = {kind: re.findall(r"`([^`]+)`", lists[kind]) for kind in ("supported", "unsupported")}
    data["api"] = [re.findall(r"`([^`]+)`", line) for line in lists["api"].splitlines()]
    if len(blocks) < 8 or not all(data.values()):
        sys.exit("The guide's code blocks or lists were not found: did their markers change?")
    (project / "guide.json").write_text(json.dumps(data), encoding="utf-8")
    (project / "project.godot").write_text(
        'config_version=5\n\n[application]\n\nconfig/name="Agent guide"\n', encoding="utf-8"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
