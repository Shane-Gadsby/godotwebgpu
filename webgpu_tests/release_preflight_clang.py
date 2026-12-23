#!/usr/bin/env python3
"""The clang pass of webgpu_tests/release_preflight.sh (task 666).

Checks the C++ files changed since a base ref with clang's -Wconditional-uninitialized and -Wsometimes-uninitialized, which find
most of what MSVC's C4701 ("potentially uninitialized local variable") finds and GCC does not. It reuses the compile commands of a
tree built with compiledb=yes (compile_commands.json) and its generated headers, and only parses (-fsyntax-only).

    release_preflight_clang.py <tree> <base ref> <jobs> <report file>

A header that changed is checked through the .cpp files next to it with the same name. thirdparty/ is left out. Files clang
cannot parse with GCC's flags are counted, not failed. Exit status 1 when a warning was found. The first line of the report is a summary.
"""

import json
import os
import shlex
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

WARNINGS = ("-Wconditional-uninitialized", "-Wsometimes-uninitialized")
COMPILERS = {"g++", "gcc", "c++", "cc", "clang", "clang++"}


def changed_files(tree, base):
    """The .cpp files to check, and every changed file (a warning in a file nobody changed is not this release's)."""
    out = subprocess.run(
        ["git", "-C", tree, "diff", "--name-only", "--diff-filter=ACMR", f"{base}...HEAD"],
        capture_output=True,
        text=True,
        check=True,
    ).stdout.split("\n")
    wanted = set()
    everything = set(filter(None, out))
    for path in everything:
        if path.startswith("thirdparty/"):
            continue
        stem, ext = os.path.splitext(path)
        if ext in (".cpp", ".cc"):
            wanted.add(path)
        elif ext in (".h", ".hpp", ".inc"):
            for sibling in (".cpp", ".cc"):
                if os.path.exists(os.path.join(tree, stem + sibling)):
                    wanted.add(stem + sibling)
    return wanted, everything


def clang_command(entry):
    args = entry["arguments"] if "arguments" in entry else shlex.split(entry["command"])
    # Drop a ccache (or similar) prefix: everything before the compiler.
    for i, a in enumerate(args):
        if os.path.basename(a) in COMPILERS:
            args = args[i + 1 :]
            break
    result = ["clang++" if entry["file"].endswith((".cpp", ".cc")) else "clang"]
    skip = False
    for a in args:
        if skip:
            skip = False
        elif a in ("-o", "-MF", "-MT", "-MQ"):
            skip = True
        elif a in ("-c", "-Werror", "-MD", "-MMD", "-MP") or a.startswith("-Werror=") or a.startswith("-fmax-errors"):
            continue
        else:
            result.append(a)
    return result + ["-fsyntax-only", "-Wno-everything", *WARNINGS, "-ferror-limit=0", "-Qunused-arguments"]


def check(tree, entry):
    proc = subprocess.run(
        clang_command(entry),
        cwd=os.path.join(tree, entry["directory"]) if not os.path.isabs(entry["directory"]) else entry["directory"],
        capture_output=True,
        text=True,
    )
    lines = [ln for ln in proc.stderr.split("\n") if "warning:" in ln and any(w[2:] in ln for w in WARNINGS)]
    return entry["file"], lines, proc.returncode != 0 and not lines, proc.stderr


def main():
    tree, base, jobs, report = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
    db_path = os.path.join(tree, "compile_commands.json")
    if not os.path.exists(db_path):
        print("no compile_commands.json: build with compiledb=yes first")
        return 2
    with open(db_path) as f:
        db = json.load(f)
    wanted, everything = changed_files(tree, base)
    entries = {}
    for entry in db:
        rel = os.path.relpath(entry["file"], tree) if os.path.isabs(entry["file"]) else entry["file"]
        if rel in wanted:
            entries[rel] = dict(entry, file=rel)
    not_built = sorted(wanted - set(entries))
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        results = list(pool.map(lambda e: check(tree, e), entries.values()))
    all_warnings = sorted({ln for _, lines, _, _ in results for ln in lines})
    warnings = [w for w in all_warnings if os.path.normpath(w.split(":", 1)[0]) in everything]
    elsewhere = len(all_warnings) - len(warnings)
    unparsed = sorted(f for f, _, bad, _ in results if bad)
    with open(report, "w") as out:
        out.write(
            f"{len(warnings)} warnings in {len(results)} files checked ({elsewhere} more in files nobody changed, left out); "
            f"{len(unparsed)} files clang could not parse, "
            f"{len(not_built)} changed files not in this build (other platforms, disabled modules)\n"
        )
        for w in warnings:
            out.write(w + "\n")
        if unparsed:
            out.write("\nNot parsed by clang with this build's flags:\n" + "\n".join(unparsed) + "\n")
    print(open(report).readline().strip())
    for w in warnings[:50]:
        print(w)
    return 1 if warnings else 0


if __name__ == "__main__":
    sys.exit(main())
