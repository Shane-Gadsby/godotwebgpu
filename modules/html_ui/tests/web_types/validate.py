#!/usr/bin/env python3
"""Checks the files `godot --html-ui-web-types` writes: the JSON schemas of their formats, patterns that compile, and that every
-godot-* property in style/properties.json is listed (so a new property shows up with no change to the generator).

usage: validate.py <folder with web-types.json, html-data.json, css-data.json> <properties.json>
Exit 0 when everything holds, 1 with the reasons printed otherwise."""

import json
import os
import re
import sys

import jsonschema

HERE = os.path.dirname(os.path.abspath(__file__))


def load(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def schema_errors(doc, schema_file):
    schema = load(os.path.join(HERE, "schemas", schema_file))
    cls = jsonschema.validators.validator_for(schema)
    cls.check_schema(schema)
    return [
        f"{'/'.join(str(p) for p in e.path)}: {e.message[:160]}"
        for e in sorted(cls(schema).iter_errors(doc), key=lambda e: list(e.path))
    ]


def names(items):
    return [i["name"] for i in items]


def main(folder, properties_json):
    problems = []
    web_types = load(os.path.join(folder, "web-types.json"))
    problems += [f"web-types.json {e}" for e in schema_errors(web_types, "web-types.schema.json")]
    if os.path.exists(os.path.join(folder, "html-data.json")):
        problems += [
            f"html-data.json {e}"
            for e in schema_errors(load(os.path.join(folder, "html-data.json")), "vscode-html-customdata.schema.json")
        ]
        problems += [
            f"css-data.json {e}"
            for e in schema_errors(load(os.path.join(folder, "css-data.json")), "vscode-css-customdata.schema.json")
        ]

    html = web_types.get("contributions", {}).get("html", {})
    css = web_types.get("contributions", {}).get("css", {})

    # Every pattern is a regular expression the IDE can compile (Python's dialect is a subset of what Java and ECMAScript accept
    # for these: no look-behind, no named groups).
    def walk(node, where):
        if isinstance(node, dict):
            if isinstance(node.get("pattern"), str):
                try:
                    re.compile(node["pattern"])
                except re.error as e:
                    problems.append(f"{where}: pattern {node['pattern']!r} does not compile: {e}")
            for k, v in node.items():
                walk(v, f"{where}/{node.get('name', k)}")
        elif isinstance(node, list):
            for v in node:
                walk(v, where)

    walk(web_types.get("contributions", {}), "contributions")

    # A name is listed once in its kind.
    for kind, items in (
        ("html/elements", html.get("elements", [])),
        ("html/attributes", html.get("attributes", [])),
        ("css/properties", css.get("properties", [])),
        ("css/pseudo-classes", css.get("pseudo-classes", [])),
        ("css/pseudo-elements", css.get("pseudo-elements", [])),
    ):
        listed = names(items)
        if not listed:
            problems.append(f"{kind} is empty")
        for n in set(listed):
            if listed.count(n) > 1:
                problems.append(f"{kind}: {n} is listed twice")

    # The engine's own table, read from the source of that table.
    expected = sorted(p["name"] for p in load(properties_json)["properties"] if p.get("name", "").startswith("-godot-"))
    listed = sorted(n for n in names(css.get("properties", [])) if n.startswith("-godot-"))
    if expected != listed:
        problems.append(
            f"css/properties: -godot-* in properties.json and in the file differ: only in json {sorted(set(expected) - set(listed))}, only in file {sorted(set(listed) - set(expected))}"
        )
    if len(expected) < 5:
        problems.append("properties.json has too few -godot-* properties to be the table")

    for p in problems:
        print("FAIL", p)
    if not problems:
        print(
            f"ok: {len(names(html.get('elements', [])))} elements, {len(names(html.get('attributes', [])))} attributes, {len(names(css.get('properties', [])))} properties, {len(names(css.get('pseudo-classes', [])))} pseudo-classes, {len(names(css.get('pseudo-elements', [])))} pseudo-elements; {len(expected)} -godot-* properties match properties.json"
        )
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
