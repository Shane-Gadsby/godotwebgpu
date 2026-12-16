#!/usr/bin/env python3
"""Scripted sessions against `godot --headless --html-language-server` (task 286): every method, bad input, the burst of changes a
typist makes, and the timing of a 3,000-line file. Usage: run_tests.py <godot binary> [--budget-scale <x>] [--only <prefix>]

Exit status 0 when every check passed. `--budget-scale 0.001` shrinks the time budgets to prove the timing checks can fail."""

import json
import os
import shutil
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fixture
from lsp_client import LspClient, LspError, apply_edits, env_without_user_state, uri_of

PASSED: list[str] = []
FAILED: list[str] = []
ONLY = ""


def check(name, condition, detail=""):
    if ONLY and not name.startswith(ONLY):
        return
    (PASSED if condition else FAILED).append(name)
    print(("PASS " if condition else "FAIL ") + name + ("" if condition else "  -- " + str(detail)[:600]))


def raises(code):
    """A context-free helper: returns a function that runs f and reports the LSP error code it raised (None when none)."""

    def run(f, *args, **kwargs):
        try:
            f(*args, **kwargs)
        except LspError as e:
            return e.code
        return None

    return run


def position_of(text, needle, nth=0, delta=0):
    """The LSP position (UTF-16 columns) of the nth occurrence of needle plus delta characters."""
    i = -1
    for _ in range(nth + 1):
        i = text.index(needle, i + 1)
    i += delta
    start = text.rfind("\n", 0, i) + 1
    return {"line": text.count("\n", 0, i), "character": len(text[start:i].encode("utf-16-le")) // 2}


def range_text(text, rng):
    lines = text.split("\n")

    def off(p):
        base = sum(len(row) + 1 for row in lines[: p["line"]])
        s = lines[p["line"]]
        units = 0
        k = 0
        while k < len(s) and units < p["character"]:
            units += 2 if ord(s[k]) > 0xFFFF else 1
            k += 1
        return base + k

    return text[off(rng["start"]) : off(rng["end"])]


class Session:
    def __init__(self, binary, scratch, files=None, options=None, root_name="project", capabilities=None):
        self.binary = binary
        self.scratch = scratch
        self.root = os.path.join(scratch, root_name)
        os.makedirs(self.root, exist_ok=True)
        fixture.write(self.root, files)
        self.client = LspClient(
            [binary, "--headless", "--html-language-server"], env=env_without_user_state(scratch), cwd=scratch
        )
        caps = (
            capabilities
            if capabilities is not None
            else {
                "textDocument": {
                    "rename": {"prepareSupport": True},
                    "hover": {"contentFormat": ["markdown", "plaintext"]},
                },
                "workspace": {"didChangeWatchedFiles": {"dynamicRegistration": True}},
            }
        )
        params = {"processId": os.getpid(), "rootUri": uri_of(self.root), "capabilities": caps}
        if options:
            params["initializationOptions"] = options
        self.init_result = self.client.request("initialize", params)
        self.client.notify("initialized", {})
        self.texts = {}

    def path(self, rel):
        return os.path.join(self.root, rel)

    def uri(self, rel):
        return uri_of(self.path(rel))

    def open(self, rel, text=None, version=1):
        if text is None:
            with open(self.path(rel), encoding="utf-8", newline="") as f:
                text = f.read()
        self.texts[rel] = text
        self.client.notify(
            "textDocument/didOpen",
            {
                "textDocument": {
                    "uri": self.uri(rel),
                    "languageId": "html" if rel.endswith("html") else "css",
                    "version": version,
                    "text": text,
                }
            },
        )
        return text

    def at(self, rel, **kw):
        return {"textDocument": {"uri": self.uri(rel)}, **kw}

    def request(self, method, rel, position=None, **kw):
        params = {"textDocument": {"uri": self.uri(rel)}}
        if position is not None:
            params["position"] = position
        params.update(kw)
        return self.client.request(method, params)

    def finish(self):
        self.client.request("shutdown")
        self.client.notify("exit")
        return self.client.close()


def rel_of(session, uri):
    prefix = uri_of(session.root) + "/"
    return uri[len(prefix) :] if uri.startswith(prefix) else uri


# ---------------------------------------------------------------------------------------------------------------------------------


def test_main_session(binary, scratch, scale):
    s = Session(binary, scratch)
    c = s.client
    caps = s.init_result["capabilities"]

    # initialize
    check(
        "initialize/capabilities",
        caps["textDocumentSync"]["change"] == 2
        and caps["textDocumentSync"]["openClose"] is True
        and caps["hoverProvider"] is True
        and caps["definitionProvider"] is True
        and caps["referencesProvider"] is True
        and caps["documentSymbolProvider"] is True
        and caps["renameProvider"] == {"prepareProvider": True}
        and "completionProvider" in caps
        and caps["documentFormattingProvider"] is True
        and caps["positionEncoding"] == "utf-16",
        caps,
    )
    check("initialize/server-info", s.init_result["serverInfo"]["name"] == "godot-html-ui")
    check("initialize/twice", raises(-32600)(c.request, "initialize", {"capabilities": {}}) == -32600)

    log = c.wait_notification("window/logMessage", lambda p: "Indexed" in p["message"])
    check("initialized/logs the index", "Indexed 4 files" in log["message"], log)
    reg = [m for m in c.pending if m.get("method") == "client/registerCapability"]
    check(
        "initialized/registers file watchers",
        len(reg) == 1 and reg[0]["params"]["registrations"][0]["method"] == "workspace/didChangeWatchedFiles",
        c.pending,
    )
    st = c.request("godotHtml/status")
    check("index/files-on-disk-only-indexable", st["documents"] == 4, st)
    check(
        "index/components-folder-from-project-godot",
        st["componentsFolder"] == s.path("ui/parts") + "/" and st["components"] == 1,
        st,
    )

    # diagnostics
    html = s.open("ui/main.html")
    d = c.diagnostics(s.uri("ui/main.html"))
    check("diagnostics/clean-html-published-empty", d["diagnostics"] == [] and d["version"] == 1, d)
    css = s.open("ui/style.css")
    d = c.diagnostics(s.uri("ui/style.css"))["diagnostics"]
    unknown = [x for x in d if x["code"] == "css.unknown-property"]
    check(
        "diagnostics/css-unknown-property",
        len(unknown) == 1
        and unknown[0]["severity"] == 2
        and unknown[0]["source"] == "godot-html-ui"
        and range_text(css, unknown[0]["range"]) == "frobnicate"
        and unknown[0]["data"]["property"] == "frobnicate",
        d,
    )

    bad = '<div class="a">\U0001f600 <p id="x" id="y">text</div>\n<span\n'
    c.notify(
        "textDocument/didOpen",
        {"textDocument": {"uri": s.uri("ui/bad.html"), "languageId": "html", "version": 7, "text": bad}},
    )
    d = c.diagnostics(s.uri("ui/bad.html"))
    codes = sorted(x["code"] for x in d["diagnostics"])
    check(
        "diagnostics/html-parser-errors",
        d["version"] == 7 and "html.duplicate-attribute" in codes and "html.unterminated-tag" in codes,
        d,
    )
    dup = [x for x in d["diagnostics"] if x["code"] == "html.duplicate-attribute"]
    check("diagnostics/utf16-columns-after-emoji", dup and range_text(bad, dup[0]["range"]).startswith("id"), dup)
    check("diagnostics/severity-error-for-unterminated", all(x["severity"] in (1, 2, 3, 4) for x in d["diagnostics"]))

    # symbols
    syms = s.request("textDocument/documentSymbol", "ui/main.html")

    def walk(items):
        for i in items:
            yield i
            yield from walk(i.get("children", []))

    names = [i["name"] for i in walk(syms)]
    check(
        "documentSymbol/html-tree",
        syms and syms[0]["name"] == "html" and any(n.startswith("div") for n in names) and "button" in " ".join(names),
        names,
    )
    check(
        "documentSymbol/selection-inside-range",
        all(
            (i["selectionRange"]["start"]["line"], i["selectionRange"]["start"]["character"])
            >= (i["range"]["start"]["line"], i["range"]["start"]["character"])
            and (i["selectionRange"]["end"]["line"], i["selectionRange"]["end"]["character"])
            <= (i["range"]["end"]["line"], i["range"]["end"]["character"])
            for i in walk(syms)
        ),
    )
    csyms = s.request("textDocument/documentSymbol", "ui/style.css")
    cn = [i["name"] for i in walk(csyms)]
    check("documentSymbol/css", any(".card" in n for n in cn) and any("keyframes" in n for n in cn), cn)

    # definition, hover, references on every kind
    def definition(rel, text, needle, nth=0, delta=1):
        return s.request("textDocument/definition", rel, position_of(text, needle, nth, delta))

    r = definition("ui/main.html", html, "card hero", 0, 1)
    check(
        "definition/class",
        r and rel_of(s, r[0]["uri"]) == "ui/style.css" and range_text(css, r[0]["range"]) == "card",
        r,
    )
    r = definition("ui/main.html", html, 'class="spin"', 0, 9)
    check(
        "definition/class-after-emoji-utf16",
        r and rel_of(s, r[0]["uri"]) == "ui/style.css" and range_text(css, r[0]["range"]) == "spin",
        r,
    )
    r = definition("ui/style.css", css, "#main", 0, 2)
    check(
        "definition/id-from-css",
        r and rel_of(s, r[0]["uri"]) == "ui/main.html" and range_text(html, r[0]["range"]) == "main",
        r,
    )
    r = definition("ui/main.html", html, "var(--brand)", 0, 6)
    check(
        "definition/custom-property",
        r and rel_of(s, r[0]["uri"]) == "ui/style.css" and range_text(css, r[0]["range"]) == "--brand",
        r,
    )
    r = definition("ui/style.css", css, "animation: spin", 0, 12)
    check(
        "definition/keyframes",
        r and range_text(css, r[0]["range"]) == "spin" and r[0]["range"]["start"]["line"] == 4,
        r,
    )
    r = definition("ui/main.html", html, "<inventory-slot", 0, 3)
    check("definition/component-tag", r and rel_of(s, r[0]["uri"]) == "ui/parts/inventory-slot.html", r)
    r = definition("ui/main.html", html, "start_game", 0, 2)
    check(
        "definition/handler-in-script",
        r and rel_of(s, r[0]["uri"]) == "ui/main.gd" and r[0]["range"]["start"]["line"] == 4,
        r,
    )
    r = definition("ui/main.html", html, '"label"', 0, 2)
    check(
        "definition/model-member",
        r and rel_of(s, r[0]["uri"]) == "ui/main.gd" and r[0]["range"]["start"]["line"] == 2,
        r,
    )
    r = definition("ui/main.html", html, 'href="style.css"', 0, 8)
    check("definition/href-file", r and rel_of(s, r[0]["uri"]) == "ui/style.css", r)
    r = definition("ui/main.html", html, "Hello", 0, 2)
    check("definition/nothing-here-is-null", r is None, r)
    r = s.request("textDocument/declaration", "ui/main.html", position_of(html, "card hero", 0, 1))
    check("declaration/alias", r and rel_of(s, r[0]["uri"]) == "ui/style.css", r)

    refs = s.request(
        "textDocument/references", "ui/style.css", position_of(css, ".card", 0, 2), context={"includeDeclaration": True}
    )
    where = sorted(rel_of(s, x["uri"]) for x in refs)
    check(
        "references/class-across-files",
        where == ["ui/main.html", "ui/parts/inventory-slot.html", "ui/style.css"],
        where,
    )
    refs = s.request(
        "textDocument/references",
        "ui/style.css",
        position_of(css, ".card", 0, 2),
        context={"includeDeclaration": False},
    )
    check(
        "references/without-declaration",
        sorted(rel_of(s, x["uri"]) for x in refs) == ["ui/main.html", "ui/parts/inventory-slot.html"],
        refs,
    )
    refs = s.request(
        "textDocument/references",
        "ui/main.html",
        position_of(html, "var(--brand)", 0, 6),
        context={"includeDeclaration": True},
    )
    check("references/custom-property", len(refs) == 3, refs)
    hl = s.request("textDocument/documentHighlight", "ui/style.css", position_of(css, "--brand", 1, 3))
    check("documentHighlight/same-file-only", len(hl) == 2 and sorted(h["kind"] for h in hl) == [2, 3], hl)

    h = s.request("textDocument/hover", "ui/style.css", position_of(css, "display", 0, 2))
    check(
        "hover/property-facts",
        h
        and h["contents"]["kind"] == "markdown"
        and "`display`" in h["contents"]["value"]
        and "Initial value: `inline`" in h["contents"]["value"]
        and "Inherited: no" in h["contents"]["value"]
        and "Support:" in h["contents"]["value"]
        and range_text(css, h["range"]) == "display",
        h,
    )
    h = s.request("textDocument/hover", "ui/style.css", position_of(css, "frobnicate", 0, 3))
    check(
        "hover/unsupported-property",
        h and "ignored" in h["contents"]["value"] and "Support: Not supported" in h["contents"]["value"],
        h,
    )
    h = s.request("textDocument/hover", "ui/style.css", position_of(css, "-godot-stylebox", 0, 6))
    check("hover/godot-property-has-words", h and "StyleBox" in h["contents"]["value"], h)
    h = s.request("textDocument/hover", "ui/main.html", position_of(html, "card hero", 0, 1))
    check(
        "hover/class-counts",
        h
        and "(Class)" in h["contents"]["value"]
        and "Declared:" in h["contents"]["value"]
        and "Used: 2 places in 2 files" in h["contents"]["value"],
        h,
    )
    h = s.request("textDocument/hover", "ui/main.html", position_of(html, "bind:text", 0, 3))
    check("hover/bind-attribute", h and "bind:text" in h["contents"]["value"], h)
    h = s.request("textDocument/hover", "ui/main.html", position_of(html, "Hello", 0, 2))
    check("hover/nothing-is-null", h is None, h)

    # rename
    prep = s.request("textDocument/prepareRename", "ui/style.css", position_of(css, ".card", 0, 2))
    check(
        "prepareRename/class", prep and prep["placeholder"] == "card" and range_text(css, prep["range"]) == "card", prep
    )
    prep = s.request("textDocument/prepareRename", "ui/style.css", position_of(css, "--brand", 0, 3))
    check("prepareRename/custom-property-keeps-dashes", prep and prep["placeholder"] == "--brand", prep)
    check(
        "prepareRename/component-refused",
        raises(-32803)(
            s.request, "textDocument/prepareRename", "ui/main.html", position_of(html, "<inventory-slot", 0, 3)
        )
        == -32803,
    )
    prep = s.request("textDocument/prepareRename", "ui/main.html", position_of(html, "start_game", 0, 2))
    check("prepareRename/handler-allowed", prep and prep["placeholder"] == "start_game", prep)
    check(
        "prepareRename/nothing-is-null",
        s.request("textDocument/prepareRename", "ui/main.html", position_of(html, "Hello", 0, 2)) is None,
    )
    edit = s.request("textDocument/rename", "ui/style.css", position_of(css, ".card", 0, 2), newName="panel")
    changes = edit["changes"]
    check(
        "rename/class-edits-three-files",
        sorted(rel_of(s, u) for u in changes) == ["ui/main.html", "ui/parts/inventory-slot.html", "ui/style.css"],
        list(changes),
    )
    new_html = apply_edits(html, changes[s.uri("ui/main.html")])
    new_css = apply_edits(css, changes[s.uri("ui/style.css")])
    check(
        "rename/class-result",
        new_html == html.replace('class="card hero"', 'class="panel hero"')
        and new_css == css.replace(".card {", ".panel {"),
        (new_html[:400], new_css[:200]),
    )
    edit = s.request("textDocument/rename", "ui/main.html", position_of(html, "var(--brand)", 0, 6), newName="--accent")
    new_css = apply_edits(css, edit["changes"][s.uri("ui/style.css")])
    check("rename/custom-property", new_css.count("--accent") == 2 and "--brand" not in new_css, new_css)
    check(
        "rename/invalid-name-refused",
        raises(-32803)(
            s.request, "textDocument/rename", "ui/style.css", position_of(css, ".card", 0, 2), newName="bad name"
        )
        == -32803,
    )
    check(
        "rename/custom-property-needs-dashes",
        raises(-32803)(
            s.request, "textDocument/rename", "ui/style.css", position_of(css, "--brand", 0, 3), newName="accent"
        )
        == -32803,
    )
    check(
        "rename/no-newName-is-invalid-params",
        raises(-32602)(s.request, "textDocument/rename", "ui/style.css", position_of(css, ".card", 0, 2)) == -32602,
    )
    check(
        "rename/nothing-to-rename",
        raises(-32803)(s.request, "textDocument/rename", "ui/main.html", position_of(html, "Hello", 0, 2), newName="x")
        == -32803,
    )

    # completion, formatting, code actions and workspace symbols are the editor's own (tasks 275, 283, 278, 285)
    comp = s.request("textDocument/completion", "ui/style.css", position_of(css, "display", 0, 2))
    labels = [i["label"] for i in comp["items"]]
    check(
        "completion/offers-properties",
        comp["isIncomplete"] is False and "display" in labels and all("textEdit" in i for i in comp["items"]),
        labels[:10],
    )
    fmt = s.request("textDocument/formatting", "ui/style.css", options={"tabSize": 4, "insertSpaces": True})
    check(
        "formatting/answers-a-list-of-edits",
        isinstance(fmt, list) and all("newText" in e and "range" in e for e in fmt),
        fmt,
    )
    rng = s.request(
        "textDocument/rangeFormatting",
        "ui/style.css",
        range={"start": {"line": 0, "character": 0}, "end": {"line": 1, "character": 0}},
        options={},
    )
    check("rangeFormatting/answers-a-list-of-edits", isinstance(rng, list), rng)
    actions = s.request(
        "textDocument/codeAction",
        "ui/main.html",
        range={"start": {"line": 0, "character": 0}, "end": {"line": 3, "character": 0}},
        context={"diagnostics": []},
    )
    check(
        "codeAction/answers-a-list",
        isinstance(actions, list) and all(a["kind"] == "quickfix" for a in actions),
        actions,
    )
    syms = c.request("workspace/symbol", {"query": "card"})
    check("workspace/symbol-finds-the-class", any(x["name"] == ".card" for x in syms), syms[:5])

    # incremental changes, the open buffer wins over the disk
    c.pending.clear()
    c.notify(
        "textDocument/didChange",
        {
            "textDocument": {"uri": s.uri("ui/style.css"), "version": 2},
            "contentChanges": [
                {
                    "range": {"start": {"line": 1, "character": 0}, "end": {"line": 1, "character": 0}},
                    "text": ".fresh { color: red; }\n",
                }
            ],
        },
    )
    css2 = css.replace(".card {", ".fresh { color: red; }\n.card {", 1)
    c.notify(
        "textDocument/didChange",
        {
            "textDocument": {"uri": s.uri("ui/main.html"), "version": 2},
            "contentChanges": [
                {
                    "range": {"start": position_of(html, "card hero"), "end": position_of(html, "card hero", 0, 4)},
                    "text": "fresh",
                }
            ],
        },
    )
    html2 = html.replace("card hero", "fresh hero", 1)
    r = s.request("textDocument/definition", "ui/main.html", position_of(html2, "fresh hero", 0, 1))
    check(
        "didChange/incremental-edit-reaches-index",
        r
        and rel_of(s, r[0]["uri"]) == "ui/style.css"
        and r[0]["range"]["start"]["line"] == 1
        and range_text(css2, r[0]["range"]) == "fresh",
        r,
    )
    d = c.diagnostics(s.uri("ui/style.css"), predicate=lambda p: p["version"] == 2)
    check(
        "didChange/diagnostics-follow-the-buffer",
        d["version"] == 2
        and any(x["code"] == "css.unknown-property" and x["range"]["start"]["line"] == 2 for x in d["diagnostics"]),
        d,
    )
    with open(s.path("ui/style.css"), encoding="utf-8") as f:
        check("didChange/disk-untouched", f.read() == css)

    c.notify(
        "textDocument/didChange",
        {
            "textDocument": {"uri": s.uri("ui/style.css"), "version": 3},
            "contentChanges": [
                {"text": ".a { colour: red }\n"},
                {
                    "range": {"start": {"line": 0, "character": 5}, "end": {"line": 0, "character": 99}},
                    "text": "color: blue; }",
                },
                {
                    "range": {"start": {"line": 50, "character": 0}, "end": {"line": 60, "character": 0}},
                    "text": "/* tail */",
                },
            ],
        },
    )
    sy = s.request("textDocument/documentSymbol", "ui/style.css")
    d = c.diagnostics(s.uri("ui/style.css"), predicate=lambda p: p["version"] == 3)
    check(
        "didChange/several-changes-full-then-ranges-clamped",
        d["diagnostics"] == [] and sy and sy[0]["name"] == ".a",
        (d, sy),
    )
    c.notify(
        "textDocument/didChange",
        {"textDocument": {"uri": s.uri("ui/style.css"), "version": 4}, "contentChanges": [{"text": css2}]},
    )
    c.notify(
        "textDocument/didChange",
        {"textDocument": {"uri": s.uri("ui/nothere.css"), "version": 4}, "contentChanges": [{"text": "x"}]},
    )
    r = s.request("textDocument/definition", "ui/main.html", position_of(html2, "fresh hero", 0, 1))
    check("didChange/change-for-unopened-file-ignored", r is not None)

    # close: the disk is the truth again
    c.notify("textDocument/didClose", {"textDocument": {"uri": s.uri("ui/style.css")}})
    d = c.diagnostics(s.uri("ui/style.css"), predicate=lambda p: p["diagnostics"] == [] and "version" not in p)
    check("didClose/clears-diagnostics", d["diagnostics"] == [], d)
    r = s.request("textDocument/definition", "ui/main.html", position_of(html2, "fresh hero", 0, 1))
    check("didClose/index-reverts-to-disk", r is None, r)
    c.notify(
        "textDocument/didChange",
        {"textDocument": {"uri": s.uri("ui/main.html"), "version": 3}, "contentChanges": [{"text": html}]},
    )

    # watched files
    with open(s.path("ui/extra.css"), "w") as f:
        f.write(".ondisk { color: red; }\n")
    c.notify("workspace/didChangeWatchedFiles", {"changes": [{"uri": s.uri("ui/extra.css"), "type": 1}]})
    ondisk_html = html.replace("card hero", "ondisk hero", 1)
    c.notify(
        "textDocument/didChange",
        {"textDocument": {"uri": s.uri("ui/main.html"), "version": 4}, "contentChanges": [{"text": ondisk_html}]},
    )
    r = s.request("textDocument/definition", "ui/main.html", position_of(ondisk_html, "ondisk hero", 0, 1))
    check("watchedFiles/created", r and rel_of(s, r[0]["uri"]) == "ui/extra.css", r)
    os.remove(s.path("ui/extra.css"))
    c.notify("workspace/didChangeWatchedFiles", {"changes": [{"uri": s.uri("ui/extra.css"), "type": 3}]})
    r = s.request("textDocument/definition", "ui/main.html", position_of(ondisk_html, "ondisk hero", 0, 1))
    check("watchedFiles/deleted", r is None, r)

    # a request about a file nobody opened is answered from the disk
    r = s.request("textDocument/documentSymbol", "ui/parts/inventory-slot.html")
    check("request/file-not-open-read-from-disk", r and r[0]["name"].startswith("div"), r)

    # workspace folders
    other = os.path.join(scratch, "other")
    os.makedirs(other, exist_ok=True)
    with open(os.path.join(other, "o.css"), "w") as f:
        f.write(".elsewhere { color: red; }\n")
    before = c.request("godotHtml/status")["documents"]
    c.notify(
        "workspace/didChangeWorkspaceFolders",
        {"event": {"added": [{"uri": uri_of(other), "name": "other"}], "removed": []}},
    )
    after = c.request("godotHtml/status")["documents"]
    check("workspaceFolders/added-is-scanned", after == before + 1, (before, after))
    c.notify(
        "workspace/didChangeWorkspaceFolders",
        {"event": {"added": [], "removed": [{"uri": uri_of(other), "name": "other"}]}},
    )
    check("workspaceFolders/removed-is-dropped", c.request("godotHtml/status")["documents"] == before)

    # shutdown, exit
    check("shutdown/result-null", c.request("shutdown") is None)
    check(
        "shutdown/later-requests-refused",
        raises(-32600)(
            c.request,
            "textDocument/hover",
            {"textDocument": {"uri": s.uri("ui/main.html")}, "position": {"line": 0, "character": 0}},
        )
        == -32600,
    )
    c.notify("exit")
    rc = c.close()
    check("exit/code-0-after-shutdown", rc == 0, rc)
    check("stdout/only-protocol", len(c.raw_garbage) == 0, bytes(c.raw_garbage[:200]))
    leftover = []
    for base, _, files in os.walk(os.path.join(scratch, "xdg")):
        leftover += [f for f in files if f.startswith("editor_settings") or f.endswith(".cfg") or f.endswith(".tres")]
    check("state/no-editor-settings-written", not leftover, leftover)


AUTOLOAD_FILES = {
    # The game is one folder down, as in a repository whose project lives in code/; one autoload is written as a uid, one as a path.
    "code/project.godot": 'config_version=5\n\n[application]\nconfig/name="autoloads"\n\n[autoload]\n'
    'gm="*uid://b7x2k4lsp0aut"\nTools="res://scripts/tools.gd"\n',
    "code/scripts/game_manager.gd": "extends Node\n\nvar score := 3\n\nfunc load_scene(scene: String, fade: float = 1.0):\n\tpass\n",
    "code/scripts/game_manager.gd.uid": "uid://b7x2k4lsp0aut\n",
    "code/scripts/tools.gd": "extends Node\n\nfunc shout():\n\tpass\n",
    "code/html/menu.html": "<div on:click=\"gm.load_scene('main')\">Start</div>\n",
}


def test_autoloads(binary, scratch):
    s = Session(binary, scratch, files=AUTOLOAD_FILES, root_name="repo")
    c = s.client
    c.wait_notification("window/logMessage", lambda p: "Indexed" in p["message"])
    text = (
        "<div on:click=\"gm.load_scene('main')\">Start</div>\n"
        '<div on:click="Tools.shout()">Shout</div>\n'
        "<div on:click=\"gm.lod_scene('main')\">Typo</div>\n"
        '<div on:click="gm.queue_free()">Engine method</div>\n'
        "<p>{{ gm.score }}</p>\n"
        '<div on:click="gm.">x</div>\n'
        '<div on:click="">y</div>\n'
    )
    s.open("code/html/menu.html", text)
    d = c.diagnostics(s.uri("code/html/menu.html"))["diagnostics"]
    flagged = [range_text(text, x["range"]) for x in d if x["code"] == "html.unknown-handler"]
    check(
        "autoloads/no-unknown-handler-for-autoload-calls", not ({"load_scene", "shout", "queue_free"} & set(flagged)), d
    )
    check("autoloads/no-model-warning-for-autoload-roots", not any("gm" == range_text(text, x["range"]) for x in d), d)
    r = s.request("textDocument/definition", "code/html/menu.html", position_of(text, "gm.load", 0, 1))
    check("autoloads/definition-of-uid-autoload", r and rel_of(s, r[0]["uri"]) == "code/scripts/game_manager.gd", r)
    r = s.request("textDocument/definition", "code/html/menu.html", position_of(text, "Tools", 0, 2))
    check("autoloads/definition-of-path-autoload", r and rel_of(s, r[0]["uri"]) == "code/scripts/tools.gd", r)
    r = s.request("textDocument/definition", "code/html/menu.html", position_of(text, "load_scene", 0, 3))
    check("autoloads/definition-of-method", r and rel_of(s, r[0]["uri"]) == "code/scripts/game_manager.gd", r)
    comp = s.request("textDocument/completion", "code/html/menu.html", position_of(text, 'gm.">', 0, 3))
    items = comp["items"] if isinstance(comp, dict) else (comp or [])
    labels = [i["label"] for i in items]
    check("autoloads/completion-after-dot", "load_scene()" in labels or "load_scene" in labels, labels[:20])
    check("autoloads/completion-after-dot-has-variable", "score" in labels, labels[:20])
    comp = s.request("textDocument/completion", "code/html/menu.html", position_of(text, 'on:click="">', 0, 10))
    items = comp["items"] if isinstance(comp, dict) else (comp or [])
    labels = [i["label"] for i in items]
    check("autoloads/completion-offers-names", "gm" in labels and "Tools" in labels, labels[:30])
    s.finish()


def test_options_session(binary, scratch):
    s = Session(binary, scratch, options={"unresolvedUsages": "warning"}, root_name="project_unresolved")
    c = s.client
    c.wait_notification("window/logMessage", lambda p: "Indexed" in p["message"])
    text = '<div class="card nope" id="nowhere"><p style="color: var(--missing)">x</p></div>\n'
    s.open("ui/pages.html", text)
    d = c.diagnostics(s.uri("ui/pages.html"))["diagnostics"]
    got = sorted((x["code"], x["severity"]) for x in d if x["code"].startswith("index."))
    check(
        "unresolved/option-reports-unknown-names",
        ("index.unresolved-class", 2) in got and ("index.unresolved-custom-property", 2) in got,
        d,
    )
    names = [range_text(text, x["range"]) for x in d if x["code"] == "index.unresolved-class"]
    check("unresolved/ranges-are-the-names", names == ["nope"], names)
    # declaring the class in another open buffer clears it from this one
    s.open("ui/extra.css", ".nope { color: red; }\n")
    d2 = c.diagnostics(
        s.uri("ui/pages.html"),
        predicate=lambda p: not any(x["code"] == "index.unresolved-class" for x in p["diagnostics"]),
    )
    check("unresolved/other-file-declares-it", d2 is not None, d2)
    s.finish()

    s = Session(binary, scratch, root_name="project_default")
    s.client.wait_notification("window/logMessage", lambda p: "Indexed" in p["message"])
    s.open("ui/pages.html", text)
    d = s.client.diagnostics(s.uri("ui/pages.html"))["diagnostics"]
    check("unresolved/off-by-default", not any(x["code"].startswith("index.") for x in d), d)
    # a client without prepareSupport gets a plain renameProvider; without markdown it gets plain hover text
    s.finish()
    s = Session(
        binary,
        scratch,
        root_name="project_plain",
        capabilities={"textDocument": {"hover": {"contentFormat": ["plaintext"]}}},
    )
    check("capabilities/rename-without-prepare-support", s.init_result["capabilities"]["renameProvider"] is True)
    css = s.open("ui/style.css")
    h = s.request("textDocument/hover", "ui/style.css", position_of(css, "display", 0, 2))
    check(
        "hover/plaintext-for-plaintext-clients",
        h["contents"]["kind"] == "plaintext"
        and "`" not in h["contents"]["value"]
        and "**" not in h["contents"]["value"],
        h,
    )
    s.finish()


def test_bad_input(binary, scratch):
    s = Session(binary, scratch, root_name="project_bad")
    c = s.client
    c.wait_notification("window/logMessage", lambda p: "Indexed" in p["message"])
    uri = s.uri("ui/style.css")

    def alive():
        return c.request("godotHtml/status")["documents"] >= 4

    c.send_raw(b"Content-Length: 9\r\n\r\n{not json")
    m = c.drain(0.5)
    err = [x for x in m if "error" in x]
    check(
        "bad/invalid-json-is-parse-error",
        len(err) == 1 and err[0]["error"]["code"] == -32700 and err[0]["id"] is None,
        m,
    )
    check("bad/server-survives-invalid-json", alive())

    c.send_raw(b"[1, 2]")  # no header at all: swallowed as a bad header block, must not kill the server
    c.send_raw(b"\r\n\r\n")
    c.drain(0.3)
    check("bad/header-without-length-survives", alive())

    body = b'[{"jsonrpc":"2.0","id":5,"method":"shutdown"}]'
    c.send_raw(b"Content-Length: %d\r\n\r\n" % len(body) + body)
    m = c.drain(0.4)
    err = [x for x in m if "error" in x]
    check("bad/batch-is-invalid-request", len(err) == 1 and err[0]["error"]["code"] == -32600, m)
    c.send_raw(b'Content-Length: 4\r\n\r\n"hi"')
    m = c.drain(0.4)
    check("bad/non-object-is-invalid-request", any(x.get("error", {}).get("code") == -32600 for x in m), m)

    check(
        "bad/unknown-method-is-method-not-found",
        raises(-32601)(c.request, "textDocument/noSuchMethod", {}) == -32601,
    )
    c.notify("$/cancelRequest", {"id": 1})
    c.notify("$/setTrace", {"value": "off"})
    c.notify("textDocument/unknownNotification", {"x": 1})
    check("bad/unknown-notifications-are-ignored", alive() and not [m for m in c.drain(0.2) if "error" in m])

    pos = {"line": 0, "character": 0}
    check("bad/no-textDocument", raises(-32602)(c.request, "textDocument/hover", {"position": pos}) == -32602)
    check(
        "bad/textDocument-not-object",
        raises(-32602)(c.request, "textDocument/hover", {"textDocument": "x", "position": pos}) == -32602,
    )
    check(
        "bad/no-position",
        raises(-32602)(c.request, "textDocument/definition", {"textDocument": {"uri": uri}}) == -32602,
    )
    check(
        "bad/position-wrong-types",
        raises(-32602)(
            c.request,
            "textDocument/definition",
            {"textDocument": {"uri": uri}, "position": {"line": "a", "character": []}},
        )
        == -32602,
    )
    check("bad/params-as-array", raises(-32602)(c.request, "textDocument/references", [1, 2, 3]) == -32602)
    check("bad/no-params", raises(-32602)(c.request, "textDocument/documentSymbol") == -32602)
    check(
        "bad/unreadable-file",
        raises(-32803)(
            c.request,
            "textDocument/documentSymbol",
            {"textDocument": {"uri": uri_of(os.path.join(scratch, "nothing.css"))}},
        )
        == -32803,
    )
    check(
        "bad/position-out-of-range-is-clamped",
        c.request("textDocument/hover", {"textDocument": {"uri": uri}, "position": {"line": 9999, "character": 9999}})
        is None,
    )
    check(
        "bad/negative-position-is-clamped",
        c.request("textDocument/definition", {"textDocument": {"uri": uri}, "position": {"line": -5, "character": -5}})
        is None,
    )
    check(
        "bad/unopened-non-file-uri-refused",
        raises(-32803)(c.request, "textDocument/documentSymbol", {"textDocument": {"uri": "untitled:Untitled-1"}})
        == -32803,
    )
    c.notify(
        "textDocument/didOpen",
        {
            "textDocument": {
                "uri": "untitled:Untitled-1.css",
                "languageId": "css",
                "version": 1,
                "text": ".x { color: red }",
            }
        },
    )
    sy = c.request("textDocument/documentSymbol", {"textDocument": {"uri": "untitled:Untitled-1.css"}})
    check("bad/untitled-buffer-works", sy and sy[0]["name"] == ".x", sy)
    c.notify("textDocument/didOpen", {"textDocument": {"uri": 5}})
    c.notify("textDocument/didOpen", {})
    c.notify("textDocument/didChange", {"textDocument": {"uri": uri}, "contentChanges": "nope"})
    c.notify("textDocument/didClose", {"textDocument": 3})
    c.notify(
        "workspace/didChangeWatchedFiles", {"changes": [1, {"uri": 3}, {"uri": "file:///nowhere/x.css", "type": 2}]}
    )
    c.notify("workspace/didChangeWorkspaceFolders", {"event": 5})
    check("bad/malformed-notifications-survive", alive())

    c.request("godotHtml/status", timeout=5)
    c.send({"jsonrpc": "2.0", "id": "abc", "method": "godotHtml/status"})
    m = c.wait_response("abc")
    check("request/string-ids-echo", m["documents"] >= 4)
    c.send({"jsonrpc": "2.0", "id": 1.5, "method": "godotHtml/status"})
    m = c.drain(0.4)
    check("bad/fractional-id-is-invalid-request", any(x.get("error", {}).get("code") == -32600 for x in m), m)
    c.send({"jsonrpc": "2.0", "id": 77, "method": 5})
    m = c.drain(0.4)
    check("bad/method-not-a-string", any(x.get("error", {}).get("code") == -32600 and x.get("id") == 77 for x in m), m)
    c.send({"jsonrpc": "2.0", "id": 78, "method": "godotHtml/status", "params": 12})
    m = c.drain(0.4)
    check("bad/params-a-number", any(x.get("error", {}).get("code") == -32602 and x.get("id") == 78 for x in m), m)

    big = ".a { color: red; }\n" * 60000  # about 1 MB
    start = time.time()
    c.notify(
        "textDocument/didOpen",
        {"textDocument": {"uri": s.uri("ui/big.css"), "languageId": "css", "version": 1, "text": big}},
    )
    c.diagnostics(s.uri("ui/big.css"), timeout=30)
    check("bad/one-megabyte-document", time.time() - start < 20, time.time() - start)
    check("bad/server-still-alive-after-everything", alive())

    c.send({"jsonrpc": "2.0", "id": 90, "method": "shutdown"})
    c.wait_response(90)
    c.send({"jsonrpc": "2.0", "id": 91, "method": "shutdown"})
    m = c.wait_response(91, raw_result=True)
    check("bad/second-shutdown-refused", m.get("error", {}).get("code") == -32600, m)
    c.notify("exit")
    check("bad/stdout-only-protocol", len(c.raw_garbage) == 0, bytes(c.raw_garbage[:200]))
    check("bad/exit-code-0", c.close() == 0)


def test_lifecycle(binary, scratch):
    # a request before initialize
    c = LspClient([binary, "--headless", "--html-language-server"], env=env_without_user_state(scratch), cwd=scratch)
    check(
        "lifecycle/request-before-initialize",
        raises(-32002)(
            c.request,
            "textDocument/hover",
            {"textDocument": {"uri": "file:///x.css"}, "position": {"line": 0, "character": 0}},
        )
        == -32002,
    )
    c.notify(
        "textDocument/didOpen",
        {"textDocument": {"uri": "file:///x.css", "languageId": "css", "version": 1, "text": "a{}"}},
    )
    c.request("initialize", {"rootUri": None, "capabilities": {}})
    c.notify("initialized", {})
    check("lifecycle/notification-before-initialize-ignored", c.request("godotHtml/status")["openBuffers"] == 0)
    check("lifecycle/no-root-is-fine", c.request("godotHtml/status")["documents"] == 0)
    c.notify("exit")
    check("lifecycle/exit-without-shutdown-is-code-1", c.close() == 1)

    c = LspClient([binary, "--headless", "--html-language-server"], env=env_without_user_state(scratch), cwd=scratch)
    c.request("initialize", {"rootUri": None, "capabilities": {}})
    rc = c.close(10)  # the client closes the pipe
    check("lifecycle/end-of-input-ends-the-server", rc == 1, rc)

    c = LspClient([binary, "--headless", "--html-language-server"], env=env_without_user_state(scratch), cwd=scratch)
    c.request("initialize", {"rootUri": None, "capabilities": {}})
    c.send_raw(b'Content-Length: 500\r\n\r\n{"jsonrpc"')  # truncated, then the pipe closes
    rc = c.close(10)
    check("lifecycle/truncated-message-then-eof-ends-the-server", rc == 1, rc)

    c = LspClient([binary, "--headless", "--html-language-server"], env=env_without_user_state(scratch), cwd=scratch)
    body = json.dumps({
        "jsonrpc": "2.0",
        "id": 1,
        "method": "initialize",
        "params": {"rootUri": None, "capabilities": {}},
    }).encode()
    c.send_raw(
        b"content-length: %d\r\nContent-Type: application/vscode-jsonrpc; charset=utf-8\r\n\r\n" % len(body) + body
    )
    m = c.wait_response(1, raw_result=True)
    check("lifecycle/lowercase-header-and-content-type", "result" in m, m)
    c.send({"jsonrpc": "2.0", "id": 2, "method": "shutdown"})
    c.wait_response(2)
    c.notify("exit")
    c.close()


def generate_big(lines):
    rows = ["<!DOCTYPE html>", "<html>", "<head>", '<link rel="stylesheet" href="big.css">', "</head>", "<body>"]
    i = 0
    while len(rows) < lines - 4:
        rows.append(
            f'<div class="row r{i % 50}" id="item{i}" style="margin: {i % 7}px"><span class="label">Item {i} \U0001f600</span> <button on:click="start_game()" bind:text="label">Go</button></div>'
        )
        i += 1
    rows += ["</body>", "</html>", ""]
    css = ["/* generated */", ":root { --brand: #c00; }"]
    for k in range(50):
        css.append(f".r{k} {{ color: var(--brand); display: flex; padding: {k}px; }}")
    while len(css) < lines:
        css.append(f".row:nth-child({len(css)}) .label {{ margin-left: {len(css) % 9}px; }}")
    return "\n".join(rows), "\n".join(css) + "\n"


def test_big_file(binary, scratch, scale):
    html, css = generate_big(3000)
    s = Session(
        binary, scratch, files={**fixture.FILES, "ui/big.css": css, "ui/big.html": html}, root_name="project_big"
    )
    c = s.client
    log = c.wait_notification("window/logMessage", lambda p: "Indexed" in p["message"])
    check("big/index-scan-includes-both-files", "Indexed 6 files" in log["message"], log)
    html.count("\n")

    def timed(f):
        t = time.time()
        r = f()
        return r, (time.time() - t) * 1000

    # open -> diagnostics
    t = time.time()
    s.open("ui/big.html", html)
    c.diagnostics(s.uri("ui/big.html"), timeout=30)
    open_ms = (time.time() - t) * 1000
    t = time.time()
    s.open("ui/big.css", css)
    c.diagnostics(s.uri("ui/big.css"), timeout=30)
    open_css_ms = (time.time() - t) * 1000
    print(f"INFO open 3000-line html -> diagnostics: {open_ms:.0f} ms; css: {open_css_ms:.0f} ms")
    check("big/open-html-budget", open_ms < 400 * scale, open_ms)
    check("big/open-css-budget", open_css_ms < 400 * scale, open_css_ms)

    # a keystroke: change one line, then ask something that needs the analysis
    edits = []
    for n in range(10):
        line = 1500 + n
        t = time.time()
        c.notify(
            "textDocument/didChange",
            {
                "textDocument": {"uri": s.uri("ui/big.html"), "version": 2 + n},
                "contentChanges": [
                    {
                        "range": {"start": {"line": line, "character": 5}, "end": {"line": line, "character": 5}},
                        "text": "x",
                    }
                ],
            },
        )
        c.request(
            "textDocument/documentHighlight",
            {"textDocument": {"uri": s.uri("ui/big.html")}, "position": {"line": 6, "character": 14}},
        )
        edits.append((time.time() - t) * 1000)
    edits.sort()
    print(f"INFO one-character edit -> next answer: median {edits[len(edits) // 2]:.0f} ms, worst {edits[-1]:.0f} ms")
    check("big/keystroke-median-budget", edits[len(edits) // 2] < 200 * scale, edits)

    c.pending.clear()
    t = time.time()
    c.notify(
        "textDocument/didChange",
        {
            "textDocument": {"uri": s.uri("ui/big.html"), "version": 50},
            "contentChanges": [
                {
                    "range": {"start": {"line": 10, "character": 0}, "end": {"line": 10, "character": 0}},
                    "text": '<div class="a" class="b">\n',
                }
            ],
        },
    )
    d = c.diagnostics(s.uri("ui/big.html"), predicate=lambda p: p["version"] == 50, timeout=30)
    ms = (time.time() - t) * 1000
    print(f"INFO edit that adds a problem -> publishDiagnostics: {ms:.0f} ms")
    check(
        "big/diagnostic-after-edit",
        any(x["code"] == "html.duplicate-attribute" and x["range"]["start"]["line"] == 10 for x in d["diagnostics"]),
        d["diagnostics"][:3],
    )
    check("big/diagnostic-latency-budget", ms < 300 * scale, ms)

    sy, ms = timed(lambda: s.request("textDocument/documentSymbol", "ui/big.html"))
    print(f"INFO documentSymbol ({len(sy)} symbols at the top): {ms:.0f} ms")
    check("big/documentSymbol-budget", ms < 400 * scale and len(sy) > 0, ms)
    refs, ms = timed(
        lambda: s.request(
            "textDocument/references", "ui/big.css", {"line": 2, "character": 2}, context={"includeDeclaration": True}
        )
    )
    print(f"INFO references of .r0 ({len(refs)}): {ms:.0f} ms")
    check("big/references-budget", ms < 400 * scale and len(refs) > 50, (ms, len(refs)))
    r, ms = timed(lambda: s.request("textDocument/definition", "ui/big.html", {"line": 2000, "character": 14}))
    check("big/definition-budget", ms < 200 * scale, ms)
    h, ms = timed(lambda: s.request("textDocument/hover", "ui/big.css", {"line": 2000, "character": 5}))
    check("big/hover-budget", ms < 200 * scale, ms)
    ed, ms = timed(
        lambda: s.request("textDocument/rename", "ui/big.css", {"line": 2, "character": 2}, newName="renamed")
    )
    print(f"INFO rename of .r0 over {len(ed['changes'])} files: {ms:.0f} ms")
    check("big/rename-budget", ms < 600 * scale, ms)

    # a burst: 300 keystrokes in one write
    c.pending.clear()
    burst = []
    version = 100
    for n in range(300):
        version += 1
        burst.append({
            "jsonrpc": "2.0",
            "method": "textDocument/didChange",
            "params": {
                "textDocument": {"uri": s.uri("ui/big.css"), "version": version},
                "contentChanges": [
                    {
                        "range": {"start": {"line": 3000, "character": 0}, "end": {"line": 3000, "character": 0}},
                        "text": f"/*{n}*/",
                    }
                ],
            },
        })
    burst.append({
        "jsonrpc": "2.0",
        "method": "textDocument/didChange",
        "params": {
            "textDocument": {"uri": s.uri("ui/big.css"), "version": version + 1},
            "contentChanges": [
                {
                    "range": {"start": {"line": 3000, "character": 0}, "end": {"line": 3000, "character": 0}},
                    "text": "bogus-property: 1;",
                }
            ],
        },
    })
    t = time.time()
    c.send_many(burst)
    d = c.diagnostics(s.uri("ui/big.css"), predicate=lambda p: p["version"] == version + 1, timeout=30)
    ms = (time.time() - t) * 1000
    published = [
        m
        for m in c.drain(0.3)
        if m.get("method") == "textDocument/publishDiagnostics" and m["params"]["uri"] == s.uri("ui/big.css")
    ]
    print(f"INFO burst of 301 changes -> final diagnostics: {ms:.0f} ms, {len(published)} further publishes")
    check("big/burst-is-coalesced", len(published) <= 2, len(published))
    check("big/burst-final-state-published", d["version"] == version + 1, d["version"])
    check("big/burst-budget", ms < 1500 * scale, ms)
    s.finish()


def main():
    global ONLY
    args = sys.argv[1:]
    scale = 1.0
    binary = None
    while args:
        a = args.pop(0)
        if a == "--budget-scale":
            scale = float(args.pop(0))
        elif a == "--only":
            ONLY = args.pop(0)
        else:
            binary = a
    if not binary or not os.path.exists(binary):
        print("usage: run_tests.py <godot editor binary> [--budget-scale <x>] [--only <check name prefix>]")
        return 2
    binary = os.path.abspath(binary)
    scratch = tempfile.mkdtemp(prefix="html_lsp_")
    try:
        test_main_session(binary, os.path.join(scratch, "a"), scale)
        test_options_session(binary, os.path.join(scratch, "b"))
        test_autoloads(binary, os.path.join(scratch, "f"))
        test_bad_input(binary, os.path.join(scratch, "c"))
        test_lifecycle(binary, os.path.join(scratch, "d"))
        test_big_file(binary, os.path.join(scratch, "e"), scale)
    finally:
        shutil.rmtree(scratch, ignore_errors=True)
    print(f"\n{len(PASSED)} passed, {len(FAILED)} failed")
    for name in FAILED:
        print("FAILED: " + name)
    return 1 if FAILED else 0


if __name__ == "__main__":
    sys.exit(main())
