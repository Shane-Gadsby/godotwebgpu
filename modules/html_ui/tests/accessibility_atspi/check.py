#!/usr/bin/env python3
"""Reads what listen.py logged (and Orca's debug log, when there is one) and says whether the assistive technology heard what the page
announced and could read the caret and the selection of its text fields.

    check.py <run dir> [--selftest]

--selftest runs the checks on an empty log (nothing heard, nothing sampled) and expects every one to fail, so a checker that cannot
fail is found out.
"""

import ast
import re
import sys
from pathlib import Path


def parse_log(text):
    events, samples = [], []
    for line in text.splitlines():
        m = re.match(r"([\d.]+) EVENT (\S+) d1=(\S+) d2=(\S+) any=(.*) src=(.*)$", line)
        if m:
            try:
                any_data = ast.literal_eval(m.group(5))
            except (ValueError, SyntaxError):
                any_data = m.group(5)
            events.append({"type": m.group(2), "d1": int(m.group(3)), "any": any_data, "src": m.group(6)})
            continue
        m = re.match(
            r"([\d.]+) SAMPLE name=('[^']*'|\"[^\"]*\") text=(.*?) caret=(-?\d+) sel=(\[.*?\]) line=(.*)$", line
        )
        if m:
            samples.append({
                "name": ast.literal_eval(m.group(2)),
                "text": ast.literal_eval(m.group(3)),
                "caret": int(m.group(4)),
                "sel": ast.literal_eval(m.group(5)),
                "line": ast.literal_eval(m.group(6)),
            })
    return events, samples


def subsequence(wanted, got):
    it = iter(got)
    return all(any(w == g for g in it) for w in wanted)


def run_checks(events, samples, orca_speech):
    results = []

    def check(name, ok):
        results.append((name, bool(ok)))

    announced = [(e["any"], e["d1"]) for e in events if e["type"] == "object:announcement"]
    check(
        "announcements reach AT-SPI in order, politeness 1 polite / 2 assertive (the same text twice is heard twice)",
        subsequence(
            [
                ("Saved one", 1),
                ("Announced one", 1),
                ("Announced one", 1),
                ("Saved two", 1),
                ("Alert text", 2),
                ("Announced two", 2),
            ],
            announced,
        ),
    )

    def has(name, **kv):
        return any(s["name"] == name and all(s[k] == v for k, v in kv.items()) for s in samples)

    check("the field's text is read, as it is", has("Name", text="hello world"))
    check("a textarea's text has its own line breaks and no more", has("Notes", text="ab\ncd ef"))
    check(
        "soft wraps are no line breaks: a wrapped textarea's text is its value",
        has("Wrapped", text="alpha beta gamma delta"),
    )
    check("a selection of 2..5 has its caret at 5", has("Name", caret=5, sel=[(2, 5)]))
    check("a caret at 3 has no selection", has("Name", caret=3, sel=[]))
    check("a changed value is read again", has("Name", text="hello"))
    check("the caret on the second line of a textarea reads that line", has("Notes", caret=4, line="cd ef"))
    check("the caret on the first line reads the first", has("Notes", caret=1, line="ab\n"))
    check("a selection across both lines is one selection", has("Notes", caret=7, sel=[(0, 7)]))

    def ev(kind, d1, src):
        return any(e["type"] == kind and e["d1"] == d1 and e["src"] == src for e in events)

    check("focus moves to the field", ev("object:state-changed:focused", 1, "Name"))
    check(
        "text-caret-moved is raised with the offset (5, then 3)",
        ev("object:text-caret-moved", 5, "Name") and ev("object:text-caret-moved", 3, "Name"),
    )
    check(
        "text-caret-moved on the textarea (4, 1, 7)", all(ev("object:text-caret-moved", c, "Notes") for c in (4, 1, 7))
    )
    check(
        "text-selection-changed is raised",
        any(e["type"] == "object:text-selection-changed" and e["src"] == "Name" for e in events),
    )
    check(
        "a deleted tail is a text-changed:delete",
        any(e["type"] == "object:text-changed:delete" and e["src"] == "Name" for e in events),
    )

    if orca_speech is not None:
        for phrase in ["Saved one", "Saved two", "Alert text", "Announced two"]:
            check(f"Orca says {phrase!r}", any(phrase == s for s in orca_speech))
        check(
            "Orca says the repeated announcement both times", sum(1 for s in orca_speech if s == "Announced one") == 2
        )
        check("Orca speaks the selected text", any(s == "llo" for s in orca_speech))
    return results


def orca_lines(path):
    if not path.exists():
        return None
    speech = []
    for line in path.read_text(errors="replace").splitlines():
        m = re.search(r"SPEECH OUTPUT: '(.*?)'( \{|$)", line)
        if m:
            speech.append(m.group(1))
    return speech


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 64
    run = Path(sys.argv[1])
    events, samples = parse_log((run / "atspi.log").read_text())
    speech = orca_lines(run / "orca.log")
    if "--selftest" in sys.argv:
        # The same checks on a log in which the assistive technology heard nothing: every one of them has to fail.
        results = run_checks([], [], [] if speech is not None else None)
        survivors = [n for n, ok in results if ok]
        print(f"selftest: {len(results) - len(survivors)} of {len(results)} checks failed on an empty log")
        for n in survivors:
            print("  still passes (the checker cannot fail here): " + n)
        return 0 if not survivors else 1
    results = run_checks(events, samples, speech)
    bad = 0
    for name, ok in results:
        print(("PASS  " if ok else "FAIL  ") + name)
        bad += 0 if ok else 1
    print(
        f"{len(results) - bad}/{len(results)} passed"
        + ("" if speech is not None else " (no Orca log: speech not checked)")
    )
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
