#!/usr/bin/env python3
"""Writes the wiki's HTML and CSS UI class reference from modules/html_ui/doc_classes/*.xml.

One Markdown page per class, laid out like Godot's own class reference (docs.godotengine.org): inheritance, description,
property, method, signal, enum and constant tables, then each member described. The XML is the source of truth, so run
this after changing a doc class and commit the result in the wiki:

    python3 modules/html_ui/docs/make_wiki_class_ref.py ../godotwebgpu.wiki
"""

import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

DOC_DIR = Path(__file__).resolve().parent.parent / "doc_classes"
GODOT_DOCS = "https://docs.godotengine.org/en/stable/classes/class_{}.html"
PAGE_PREFIX = "HTML-CSS-UI-Class-"


def own_classes():
    return sorted(p.stem for p in DOC_DIR.glob("*.xml"))


OWN = set(own_classes())


def class_link(name):
    if not name:
        return ""
    if name.endswith("[]"):
        return class_link(name[:-2]) + "[]"
    if name.startswith("Array[") and name.endswith("]"):
        return "Array[" + class_link(name[6:-1]) + "]"
    if name in OWN:
        return f"[{name}]({PAGE_PREFIX}{name})"
    if name in ("void",):
        return "void"
    if name in ("int", "float", "bool"):
        return f"[{name}]({GODOT_DOCS.format(name.lower())})"
    return f"[{name}]({GODOT_DOCS.format(name.lower())})"


def type_link(elem):
    t = elem.get("type", "void")
    enum = elem.get("enum")
    if enum:
        cls, _, en = enum.rpartition(".")
        if cls in OWN:
            return f"[{en}]({PAGE_PREFIX}{cls}#enum-{en.lower()})"
        return f"`{enum}`"
    return class_link(t)


def anchor(kind, name):
    return f"{kind}-{name.replace('_', '-').lower()}"


def member_ref(cls, kind, name):
    target_cls, _, member = name.rpartition(".")
    target_cls = target_cls or cls
    if target_cls in OWN:
        page = "" if target_cls == cls else f"{PAGE_PREFIX}{target_cls}"
        return f"[`{name}`]({page}#{anchor(kind, member)})"
    return f"`{name}`"


def bbcode(text, cls):
    if not text:
        return ""
    lines = [line.strip() for line in text.strip("\n").split("\n")]
    text = "\n".join(lines)

    def codeblock(m):
        body = m.group(2)
        lang = m.group(1) or ""
        return f"\n```{lang}\n{body.strip()}\n```\n"

    text = re.sub(r"\[codeblocks\]\s*", "", text)
    text = re.sub(r"\s*\[/codeblocks\]", "", text)
    text = re.sub(r"\[(gdscript|csharp)\](.*?)\[/\1\]", lambda m: codeblock(m), text, flags=re.S)
    text = re.sub(r"\[codeblock(?: lang=(\w+))?\](.*?)\[/codeblock\]", codeblock, text, flags=re.S)
    text = re.sub(r"\[code(?: skip-lint)?\](.*?)\[/code\]", lambda m: "`" + m.group(1) + "`", text, flags=re.S)
    text = re.sub(r"\[b\](.*?)\[/b\]", r"**\1**", text, flags=re.S)
    text = re.sub(r"\[i\](.*?)\[/i\]", r"*\1*", text, flags=re.S)
    text = re.sub(r"\[url=(.*?)\](.*?)\[/url\]", r"[\2](\1)", text, flags=re.S)
    text = re.sub(r"\[param (\w+)\]", r"`\1`", text)
    for kind, akind in (
        ("method", "method"),
        ("member", "property"),
        ("signal", "signal"),
        ("constant", "constant"),
        ("enum", "enum"),
        ("theme_item", "theme-item"),
    ):
        text = re.sub(rf"\[{kind} ([\w.@]+)\]", lambda m, a=akind: member_ref(cls, a, m.group(1)), text)
    text = re.sub(r"\[(\w+)\]", lambda m: class_link(m.group(1)) if m.group(1)[0].isupper() else m.group(0), text)
    text = text.replace("[br]", "  \n")
    text = text.replace("&lt;", "<").replace("&gt;", ">")
    return text.strip()


def escape_cell(s):
    return s.replace("|", "\\|").replace("\n", " ")


def signature(m, cls):
    params = []
    for p in sorted(m.findall("param"), key=lambda e: int(e.get("index"))):
        s = f"{p.get('name')}: {type_link(p)}"
        if p.get("default") is not None:
            s += f" = {p.get('default')}"
        params.append(s)
    q = m.get("qualifiers")
    sig = f"[{m.get('name')}](#{anchor('method', m.get('name'))})({', '.join(params)})"
    if q:
        sig += f" {q}"
    return sig


def write_class(path, out_dir):
    root = ET.parse(path).getroot()
    cls = root.get("name")
    o = []
    o.append(f"**Inherits:** {class_link(root.get('inherits', 'Object'))}")
    inheritors = sorted(
        ET.parse(p).getroot().get("name") for p in DOC_DIR.glob("*.xml") if ET.parse(p).getroot().get("inherits") == cls
    )
    if inheritors:
        o.append(f"**Inherited by:** {', '.join(class_link(c) for c in inheritors)}")
    o.append("")
    o.append(bbcode(root.findtext("brief_description"), cls))
    o.append("")
    o.append("## Description")
    o.append("")
    o.append(bbcode(root.findtext("description"), cls) or "*No description.*")
    o.append("")
    tutorials = root.findall("tutorials/link")
    if tutorials:
        o.append("## Tutorials")
        o.append("")
        for t in tutorials:
            o.append(f"- [{t.get('title', t.text)}]({t.text.strip()})")
        o.append("")

    members = root.findall("members/member")
    methods = root.findall("methods/method")
    signals = root.findall("signals/signal")
    constants = root.findall("constants/constant")

    if members:
        o.append("## Properties")
        o.append("")
        o.append("| Type | Name | Default |")
        o.append("| --- | --- | --- |")
        for m in members:
            default = m.get("default")
            o.append(
                f"| {type_link(m)} | [{m.get('name')}](#{anchor('property', m.get('name'))}) | "
                f"{('`' + escape_cell(default) + '`') if default is not None else ''} |"
            )
        o.append("")
    if methods:
        o.append("## Methods")
        o.append("")
        o.append("| Returns | Method |")
        o.append("| --- | --- |")
        for m in methods:
            o.append(f"| {type_link(m.find('return'))} | {escape_cell(signature(m, cls))} |")
        o.append("")
    if signals:
        o.append("## Signals")
        o.append("")
        for s in signals:
            params = ", ".join(
                f"{p.get('name')}: {type_link(p)}"
                for p in sorted(s.findall("param"), key=lambda e: int(e.get("index")))
            )
            o.append(f'<a id="{anchor("signal", s.get("name"))}"></a>')
            o.append(f"### {s.get('name')}({params})")
            o.append("")
            o.append(bbcode(s.findtext("description"), cls) or "*No description.*")
            o.append("")
    enums = {}
    plain = []
    for c in constants:
        (enums.setdefault(c.get("enum"), []) if c.get("enum") else plain).append(c)
    if enums:
        o.append("## Enumerations")
        o.append("")
        for en, items in enums.items():
            o.append(f'<a id="enum-{en.lower()}"></a>')
            o.append(f"### enum {en}")
            o.append("")
            for c in items:
                o.append(f"- **{c.get('name')}** = `{c.get('value')}`  ")
                desc = bbcode(c.text, cls)
                if desc:
                    o.append(f"  {desc}")
            o.append("")
    if plain:
        o.append("## Constants")
        o.append("")
        for c in plain:
            o.append(f'<a id="{anchor("constant", c.get("name"))}"></a>')
            o.append(f"- **{c.get('name')}** = `{c.get('value')}`  ")
            desc = bbcode(c.text, cls)
            if desc:
                o.append(f"  {desc}")
        o.append("")
    if members:
        o.append("## Property Descriptions")
        o.append("")
        for m in members:
            o.append(f'<a id="{anchor("property", m.get("name"))}"></a>')
            default = m.get("default")
            o.append(f"### {m.get('name')}: {type_link(m)}" + (f" = `{default}`" if default is not None else ""))
            o.append("")
            setter, getter = m.get("setter"), m.get("getter")
            if setter or getter:
                acc = []
                if setter:
                    acc.append(f"`{setter}(value)`")
                if getter:
                    acc.append(f"`{getter}()`")
                o.append("Accessors: " + ", ".join(acc))
                o.append("")
            o.append(bbcode(m.text, cls) or "*No description.*")
            o.append("")
    if methods:
        o.append("## Method Descriptions")
        o.append("")
        for m in methods:
            o.append(f'<a id="{anchor("method", m.get("name"))}"></a>')
            plain_sig = signature(m, cls).replace(
                f"[{m.get('name')}](#{anchor('method', m.get('name'))})", m.get("name")
            )
            o.append(f"### {type_link(m.find('return'))} {plain_sig}")
            o.append("")
            o.append(bbcode(m.findtext("description"), cls) or "*No description.*")
            o.append("")
    o.append("---")
    o.append(
        "*Generated from `modules/html_ui/doc_classes/"
        + path.name
        + "` by `modules/html_ui/docs/make_wiki_class_ref.py`. Edit the XML, not this page.*"
    )
    (out_dir / f"{PAGE_PREFIX}{cls}.md").write_text("\n".join(o) + "\n", encoding="utf-8")
    return cls, bbcode(root.findtext("brief_description"), cls)


def main():
    out_dir = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(".")
    index = []
    for p in sorted(DOC_DIR.glob("*.xml")):
        index.append(write_class(p, out_dir))
    lines = [
        "Every class the HTML and CSS UI module adds, in the layout of Godot's own class reference. These pages are",
        "generated from the module's documentation XML, the same text the editor's built-in help shows (press F1 and",
        "search for the class).",
        "",
        "| Class | Summary |",
        "| --- | --- |",
    ]
    for cls, brief in index:
        lines.append(f"| {class_link(cls)} | {escape_cell(brief)} |")
    (out_dir / "HTML-CSS-UI-Class-Reference.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"wrote {len(index)} class pages and the index to {out_dir}")


if __name__ == "__main__":
    main()
