#!/usr/bin/env python3
"""Pre-commit check: a test script gets its browser from webgpu_tests/lib/launch.mjs, never from its own launch call.

Why: Playwright launches headless by default, and a headless Chrome gets only the swiftshader fallback adapter, so a run
that forgot `headless`, the WebGPU flags or Playwright's swiftshader default removal silently tests the wrong thing
(TASKS.md section 3 trap 43; board task 133 found 2 of 47 scripts flagless, and the user caught flagless runs three
times). lib/launch.mjs sets `headless` explicitly on every launch and refuses a headless real-GPU one.

Rejected, outside lib/launch.mjs and the baseline:
  - a Playwright `.launch(` / `launchPersistentContext(` call,
  - a hard-coded system Chrome path (`/usr/bin/google-chrome`, `Google Chrome.app`, `Chrome\\Application\\chrome.exe`),
    which belongs to launch.mjs's chromeExecutable().
Comment lines are ignored.

The baseline (launch_baseline.txt) lists archived one-off scripts (webgpu_notes/work/) written before the helper; a new
file is never added to it. Shrink it, do not grow it.

Usage: check_launches.py [files...]      (pre-commit passes the changed files)
       check_launches.py --all           (every tracked script)
       check_launches.py --write-baseline
"""

import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HELPER = "webgpu_tests/lib/launch.mjs"
EXEMPT = {HELPER, "webgpu_tests/lib/test_launch.mjs"}  # the helper, and the test that feeds the lint bad launches
BASELINE = ROOT / "webgpu_tests/lib/launch_baseline.txt"
EXTENSIONS = {".mjs", ".js", ".cjs", ".ts"}
SKIP_PARTS = {"node_modules", "thirdparty", ".git"}

PATTERNS = [
    (re.compile(r"\.launch\s*\("), "a Playwright .launch(...) call"),
    (re.compile(r"\blaunchPersistentContext\s*\("), "a Playwright launchPersistentContext(...) call"),
    (
        re.compile(r"/usr/bin/(?:google-chrome|chromium)|Google Chrome\.app|Chrome\\+Application\\+chrome\.exe"),
        "a hard-coded browser path",
    ),
]


def is_comment(line: str) -> bool:
    s = line.strip()
    return s.startswith(("//", "*", "/*"))


def check_text(text: str) -> list[tuple[int, str]]:
    problems = []
    for number, line in enumerate(text.splitlines(), 1):
        if is_comment(line):
            continue
        for pattern, what in PATTERNS:
            if pattern.search(line):
                problems.append((number, what))
    return problems


def load_baseline() -> set[str]:
    if not BASELINE.exists():
        return set()
    return {x.strip() for x in BASELINE.read_text().splitlines() if x.strip() and not x.startswith("#")}


def tracked_scripts() -> list[str]:
    out = subprocess.run(["git", "ls-files"], cwd=ROOT, capture_output=True, text=True, check=True).stdout
    return [p for p in out.splitlines() if Path(p).suffix in EXTENSIONS]


def relative(path: str) -> str:
    p = Path(path)
    if not p.is_absolute():
        p = (Path.cwd() / p).resolve()
    try:
        return p.relative_to(ROOT).as_posix()
    except ValueError:
        return p.as_posix()


def violations(paths: list[str]) -> dict[str, list[tuple[int, str]]]:
    found = {}
    for path in paths:
        rel = relative(path)
        if rel in EXEMPT or Path(rel).suffix not in EXTENSIONS or SKIP_PARTS & set(Path(rel).parts):
            continue
        file = ROOT / rel
        if not file.is_file():
            continue
        problems = check_text(file.read_text(errors="replace"))
        if problems:
            found[rel] = problems
    return found


def main(argv: list[str]) -> int:
    args = argv[1:]
    if args == ["--write-baseline"]:
        names = sorted(violations(tracked_scripts()))
        BASELINE.write_text(
            "# Scripts written before lib/launch.mjs that still launch a browser themselves (archived one-offs).\n"
            "# check_launches.py skips them. Shrink this list; never add to it: a new script imports lib/launch.mjs.\n"
            + "".join(f"{n}\n" for n in names)
        )
        print(f"wrote {len(names)} entries to {BASELINE.relative_to(ROOT)}")
        return 0
    paths = tracked_scripts() if args == ["--all"] else args
    baseline = load_baseline()
    bad = {rel: p for rel, p in violations(paths).items() if rel not in baseline}
    for rel, problems in sorted(bad.items()):
        for number, what in problems:
            print(f"{rel}:{number}: {what} outside webgpu_tests/lib/launch.mjs")
    if bad:
        print(
            "\nLaunch browsers with launchChrome() / launchFirefox() / launchBrowser() from webgpu_tests/lib/launch.mjs: it sets "
            "`headless` explicitly, the real-GPU flags and the adapter assertion (webgpu_tests/README.md, 'Launching a browser')."
        )
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
