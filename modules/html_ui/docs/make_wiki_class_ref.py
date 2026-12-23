#!/usr/bin/env python3
"""Writes the wiki's HTML and CSS UI class reference from modules/html_ui/doc_classes/*.xml.

One Markdown page per class, laid out like Godot's own class reference (docs.godotengine.org): inheritance, description,
property, method, signal, enum and constant tables, then each member described. The XML is the source of truth, so run
this after changing a doc class and commit the result in the wiki:

    python3 modules/html_ui/docs/make_wiki_class_ref.py [wiki folder]            write the pages
    python3 modules/html_ui/docs/make_wiki_class_ref.py --check [wiki folder]    write nothing; exit 1 and print what differs
                                                                                 when the wiki pages are not what the XML gives

The wiki folder defaults to the godotwebgpu.wiki clone next to this repository. Never edit a generated page by hand: the next run
undoes it (--check finds it). Put the text in the class XML, or fix this script when a page comes out wrong. Keep in mind:

- Each line of a description is a paragraph of its own (Godot's own help does the same) and a line that starts with "- " is a list
  item. Code blocks keep their indentation and everything inside [code] is left alone.
- A member that only overrides a property of a base class (`overrides=`) has no description in the XML (doctool drops it): say
  what it does in the class description.
- Links to the engine's own classes go to docs.godotengine.org, links to classes in doc_classes/ stay in the wiki. A link in the
  XML to a member of this module that does not exist makes the run fail.
"""

import difflib
import re
import sys
import textwrap
import xml.etree.ElementTree as ET
from pathlib import Path

DOC_DIR = Path(__file__).resolve().parent.parent / "doc_classes"
REPO_ROOT = Path(__file__).resolve().parents[3]
DEFAULT_WIKI = REPO_ROOT.parent / "godotwebgpu.wiki"
GODOT_DOCS = "https://docs.godotengine.org/en/stable/classes/class_{}.html"
PAGE_PREFIX = "HTML-CSS-UI-Class-"

# Classes of the editor's own tooling (registered only in the editor, for its scenes and tests): listed apart in the index.
EDITOR_INTERNALS = {
    "EditorHtmlLanguage",
    "HtmlBreadcrumbBar",
    "HtmlBreadcrumbs",
    "HtmlCodeColors",
    "HtmlCodeEditor",
    "HtmlCodeHighlighter",
    "HtmlCodeHover",
    "HtmlCodeNavigation",
    "HtmlCodeProblems",
    "HtmlGoToDialog",
    "HtmlOutlineProvider",
    "HtmlRenameDialog",
    "HtmlUsagesPanel",
    "ThemeVariantPreview",
}

INDEX_PAGE = PAGE_PREFIX + "Reference.md"


def own_classes():
    return sorted(p.stem for p in DOC_DIR.glob("*.xml"))


OWN = set(own_classes())


def own_members():
    """{class: {kind: names}} for what each class of this module declares, kinds as the page anchors name them."""
    found = {}
    for p in DOC_DIR.glob("*.xml"):
        root = ET.parse(p).getroot()
        found[root.get("name")] = {
            "property": {e.get("name") for e in root.findall("members/member")},
            "method": {e.get("name") for e in root.findall("methods/method")},
            "signal": {e.get("name") for e in root.findall("signals/signal")},
            "constant": {e.get("name") for e in root.findall("constants/constant")},
            "enum": {e.get("enum") for e in root.findall("constants/constant") if e.get("enum")},
        }
    return found


OWN_MEMBERS = own_members()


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
    return f"[{name}]({GODOT_DOCS.format(name.lower())})"


def enum_link(enum):
    """A link for `Class.Enum`: this module's page, or the engine's class reference. A global enum (no class) is only named."""
    cls, _, en = enum.rpartition(".")
    if not cls:
        return f"`{enum}`"
    if cls in OWN:
        return f"[{en}]({PAGE_PREFIX}{cls}#enum-{en.lower()})"
    return f"[{en}]({GODOT_DOCS.format(cls.lower())}#enum-{cls.lower()}-{en.lower()})"


def type_link(elem):
    t = elem.get("type", "void")
    enum = elem.get("enum")
    if enum:
        return enum_link(enum)
    return class_link(t)


def anchor(kind, name):
    return f"{kind}-{name.replace('_', '-').lower()}"


def member_ref(cls, kind, name):
    target_cls, _, member = name.rpartition(".")
    # A bare name is a member of this class, or else of a class that is not ours (`[enum Key]`, `[constant ERR_PARSE_ERROR]`)
    if not target_cls and member not in OWN_MEMBERS[cls].get(kind, ()):
        return f"`{name}`"
    target_cls = target_cls or cls
    if target_cls in OWN:
        page = "" if target_cls == cls else f"{PAGE_PREFIX}{target_cls}"
        return f"[`{name}`]({page}#{anchor(kind, member)})"
    return f"`{name}`"


def code_span(text):
    if "`" in text:
        return "`` " + text + " ``"
    return "`" + text + "`"


def inline(text, cls):
    """One paragraph of BBCode as Markdown. Everything that comes out as Markdown is parked while the rest is converted, so
    a class name inside code, or the text of a link, is never taken for a class link."""
    parked = []

    def park(md):
        parked.append(md)
        return f"\x00{len(parked) - 1}\x00"

    text = re.sub(r"\[code(?: skip-lint)?\](.*?)\[/code\]", lambda m: park(code_span(m.group(1))), text, flags=re.S)
    text = re.sub(r"\[url=(.*?)\](.*?)\[/url\]", lambda m: park(f"[{m.group(2)}]({m.group(1)})"), text, flags=re.S)
    text = re.sub(r"\[param (\w+)\]", lambda m: park(f"`{m.group(1)}`"), text)
    for kind, akind in (
        ("method", "method"),
        ("member", "property"),
        ("signal", "signal"),
        ("constant", "constant"),
        ("enum", "enum"),
        ("theme_item", "theme-item"),
    ):
        text = re.sub(rf"\[{kind} ([\w.@/]+)\]", lambda m, a=akind: park(member_ref(cls, a, m.group(1))), text)
    text = re.sub(r"\[kbd\](.*?)\[/kbd\]", lambda m: park(f"<kbd>{m.group(1)}</kbd>"), text, flags=re.S)
    text = re.sub(r"\[([A-Z]\w*)\](?!\()", lambda m: park(class_link(m.group(1))), text)
    text = re.sub(r"\[b\](.*?)\[/b\]", r"**\1**", text, flags=re.S)
    text = re.sub(r"\[i\](.*?)\[/i\]", r"*\1*", text, flags=re.S)
    text = text.replace("[br]", "  \n")
    # Raw angle brackets and entities are HTML to Markdown
    text = re.sub(r"<(?=[A-Za-z/!?])", "&lt;", text)
    text = re.sub(r"&(?=#?\w+;)", "&amp;", text)
    return re.sub("\x00(\\d+)\x00", lambda m: parked[int(m.group(1))], text)


def bbcode(text, cls):
    """A description as Markdown. Each line is a paragraph, a run of "- " lines is a list, code blocks keep their indentation."""
    if not text:
        return ""
    text = re.sub(r"\[codeblocks\]\s*|\s*\[/codeblocks\]", "", text)
    text = re.sub(r"\[(gdscript|csharp)\]", r"[codeblock lang=\1]", text)
    text = re.sub(r"\[/(gdscript|csharp)\]", "[/codeblock]", text)
    blocks = []
    for i, part in enumerate(re.split(r"(\[codeblock(?: lang=\w+)?\].*?\[/codeblock\])", text, flags=re.S)):
        m = re.fullmatch(r"\[codeblock(?: lang=(\w+))?\](.*?)\[/codeblock\]", part, flags=re.S)
        if m:
            # The lines carry the indent of the XML as well: take away what they all share
            body = textwrap.dedent(m.group(2).strip("\n").rstrip()) if m.group(2).strip() else ""
            blocks.append(f"```{m.group(1) or ''}\n{body}\n```")
            continue
        items = []
        for line in (raw.strip() for raw in part.split("\n")):
            if not line:
                continue
            if line.startswith("- ") and items and items[-1].startswith("- "):
                items[-1] += "\n" + inline(line, cls)
            else:
                items.append(inline(line, cls))
        blocks.extend(items)
    return "\n\n".join(blocks).strip()


def escape_cell(s):
    return re.sub(r"\s*\n\s*", " ", s).replace("|", "\\|")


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


def experimental(elem, kind):
    if elem.get("experimental") is None:
        return []
    return [f"**Experimental:** this {kind} may be changed or removed in future versions.", ""]


def override_note(m):
    base = m.get("overrides")
    if base is None:
        return []
    ref = class_link(base)
    return [f"Overrides the property of {ref} with the same name; only its default differs here.", ""]


def write_class(path):
    """Returns the page text of one class and its brief description."""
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
    o.extend(experimental(root, "class"))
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
                f"{(code_span(escape_cell(default))) if default is not None else ''} |"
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
            o.extend(experimental(s, "signal"))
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
                o.append(f'<a id="{anchor("constant", c.get("name"))}"></a>')
                o.append(f"- **{c.get('name')}** = `{c.get('value')}`  ")
                if c.get("experimental") is not None:
                    o.append("  **Experimental:** this value may be changed or removed in future versions.")
                desc = bbcode(c.text, cls)
                if desc:
                    o.append("  " + desc.replace("\n", "\n  "))
            o.append("")
    if plain:
        o.append("## Constants")
        o.append("")
        for c in plain:
            o.append(f'<a id="{anchor("constant", c.get("name"))}"></a>')
            o.append(f"- **{c.get('name')}** = `{c.get('value')}`  ")
            if c.get("experimental") is not None:
                o.append("  **Experimental:** this constant may be changed or removed in future versions.")
            desc = bbcode(c.text, cls)
            if desc:
                o.append("  " + desc.replace("\n", "\n  "))
        o.append("")
    if members:
        o.append("## Property Descriptions")
        o.append("")
        for m in members:
            o.append(f'<a id="{anchor("property", m.get("name"))}"></a>')
            default = m.get("default")
            o.append(
                f"### {m.get('name')}: {type_link(m)}" + (f" = {code_span(default)}" if default is not None else "")
            )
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
            o.extend(experimental(m, "property"))
            o.extend(override_note(m))
            desc = bbcode(m.text, cls)
            if desc or m.get("overrides") is None:
                o.append(desc or "*No description.*")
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
            o.extend(experimental(m, "method"))
            o.append(bbcode(m.findtext("description"), cls) or "*No description.*")
            o.append("")
    o.append("---")
    o.append(
        "*Generated from `modules/html_ui/doc_classes/"
        + path.name
        + "` by `modules/html_ui/docs/make_wiki_class_ref.py`. Edit the XML, not this page.*"
    )
    return cls, "\n".join(o) + "\n", bbcode(root.findtext("brief_description"), cls)


def generate():
    """All pages as {file name: text}."""
    pages = {}
    index = []
    for p in sorted(DOC_DIR.glob("*.xml")):
        cls, text, brief = write_class(p)
        pages[f"{PAGE_PREFIX}{cls}.md"] = text
        index.append((cls, brief))
    lines = [
        "Every class the HTML and CSS UI module adds, in the layout of Godot's own class reference. These pages are",
        "generated from the module's documentation XML, the same text the editor's built-in help shows (press F1 and",
        "search for the class).",
        "",
        "| Class | Summary |",
        "| --- | --- |",
    ]
    for cls, brief in index:
        if cls not in EDITOR_INTERNALS:
            lines.append(f"| {class_link(cls)} | {escape_cell(brief)} |")
    lines += [
        "",
        "## Editor internals",
        "",
        "These classes belong to the editor's HTML and CSS tooling: the UI main screen and the script editor's support for",
        "`.html` and `.css` files (completion, hover, navigation, problems, breadcrumbs, rename). They exist only in the",
        "editor, and are registered so that the editor's own scenes and the module's tests can reach their signals. A game",
        "or a plugin has no need of them.",
        "",
        "| Class | Summary |",
        "| --- | --- |",
    ]
    for cls, brief in index:
        if cls in EDITOR_INTERNALS:
            lines.append(f"| {class_link(cls)} | {escape_cell(brief)} |")
    pages[INDEX_PAGE] = "\n".join(lines) + "\n"
    return pages


def broken_links(pages):
    """Links inside the generated pages (a member of this module, an enum) that point at an anchor no page has."""
    ids = {name[:-3]: set(re.findall(r'<a id="([^"]+)"></a>', text)) for name, text in pages.items()}
    bad = []
    for name, text in pages.items():
        for target, frag in re.findall(r"\]\(([\w-]*)#([\w-]+)\)", text):
            page = target or name[:-3]
            if page in ids and frag not in ids[page]:
                bad.append(f"{name}: link to {page}#{frag} has no target")
    return sorted(set(bad))


def check(pages, wiki):
    """Prints what differs between the generated pages and the wiki folder. Returns True when there is nothing."""
    ok = True
    for name, text in sorted(pages.items()):
        f = wiki / name
        have = f.read_text(encoding="utf-8") if f.exists() else None
        if have == text:
            continue
        ok = False
        if have is None:
            print(f"missing in the wiki: {name}")
            continue
        print(f"differs: {name}")
        diff = list(
            difflib.unified_diff(have.splitlines(), text.splitlines(), "wiki", "from the XML", lineterm="", n=0)
        )
        for line in diff[:24]:
            print("    " + (line if len(line) < 220 else line[:217] + "..."))
        if len(diff) > 24:
            print(f"    ... {len(diff) - 24} more lines")
    for f in sorted(wiki.glob(PAGE_PREFIX + "*.md")):
        if f.name not in pages:
            ok = False
            print(f"stale page, no class XML any more: {f.name}")
    return ok


def main():
    args = [a for a in sys.argv[1:] if a != "--check"]
    do_check = "--check" in sys.argv[1:]
    wiki = Path(args[0]) if args else DEFAULT_WIKI
    if not wiki.is_dir():
        print(f"no wiki folder at {wiki}: pass it as the argument")
        return 2
    pages = generate()
    bad = broken_links(pages)
    for b in bad:
        print("broken link:", b)
    if do_check:
        ok = check(pages, wiki) and not bad
        print(
            "the wiki class pages match the XML"
            if ok
            else "the wiki class pages do not match the XML: run this script without --check and commit the wiki"
        )
        return 0 if ok else 1
    for name, text in pages.items():
        (wiki / name).write_text(text, encoding="utf-8")
    print(f"wrote {len(pages) - 1} class pages and the index to {wiki}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
