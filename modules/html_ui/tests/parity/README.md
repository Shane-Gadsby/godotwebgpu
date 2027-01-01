# html_ui parity harness

Proves that `HtmlView` lays a page out the way Chrome does. It compares geometry only, never pixels.

## What is promised

The "1:1" definition from `modules/html_ui/DESIGN.md` ("Layout dump"): for each fixture, every element Chrome gives a
box has a box in `HtmlView._dump_layout()` with the same path, and

- its border box (x, y, w, h, in view space, no scroll) is within 0.5 px of Chrome's `getBoundingClientRect()`;
- its text fragments (Chrome: `Range.getClientRects()` of each child text node, in order) match in count, and each
  fragment box is within 0.5 px.

`compare.mjs` reports geometry and text separately, and lists elements present in one dump and not the other.

Fixtures are 800x600 viewport, device scale factor 1. Every fixture loads one font through `@font-face` from
`fonts/` (Inter Regular and Bold, SIL OFL, copied from `thirdparty/fonts/`; the repo holds no TTF, so it is the
woff2 build, which Chrome and Godot both read) and sets `font-family` on `html`, so no system font can leak in. The
`url(../fonts/...)` is relative to the fixture, which resolves the same way over http in Chrome and under `res://`
in Godot. Avoid italic (Chrome would synthesise it) and non-ASCII text.

Dump conventions, so both sides agree:

- Elements only, in tree order. `display: none` subtrees and `<head>` are omitted, and so are `display: contents`
  elements (no box). `<br>` and `<wbr>` are omitted too. Their `:nth-child` position still counts for siblings.
- `path` is tag names joined with `>`, each `tag:nth-child(n)` from `html` down. `html` and `body` carry no suffix
  (the comparator accepts either spelling for those two).
- Numbers are rounded to 1/1000 px. Chrome's own layout snaps to 1/64 px, which the 0.5 px tolerance absorbs.

## Run

```bash
# whole run, against the Godot binary built from this worktree (bin/godot.linuxbsd.editor.x86_64):
modules/html_ui/tests/parity/run.sh
modules/html_ui/tests/parity/run.sh --binary /path/to/godot --verbose flex_gap grid_areas
modules/html_ui/tests/parity/run.sh --json > parity.json      # for the dashboard

# regenerate the Chrome references (only when a fixture or Chrome changed; commit the result):
modules/html_ui/tests/parity/run.sh --refresh-references --no-godot
node modules/html_ui/tests/parity/chrome_dump.mjs [fixture ...]

# the comparator's own tests (synthetic dumps, includes the 0.6 px failure):
node modules/html_ui/tests/parity/compare.test.mjs
```

The pieces:

- `chrome_dump.mjs`: Playwright with the system Chrome (falls back to Playwright's chromium, and says which it used),
  headless on purpose (only DOM geometry is read, nothing GPU-rendered). Serves the folder on a random port, waits for
  every declared face to load, walks the DOM, writes `references/<fixture>.json`. It reuses an existing Playwright
  install (`PLAYWRIGHT_DIR=<node_modules>`, else `webgpu_tests/*/node_modules` of this checkout or the main one).
- `godot_dump.gd`: a `SceneTree` script. Makes an 800x600 `HtmlView` per fixture, `load_html_string(text, path)`,
  `update_now()`, writes `_dump_layout()` to `results/<fixture>.json` (git-ignored). This folder is its own Godot
  project (`project.godot`), so `res://fixtures` and `res://fonts` exist.
- `compare.mjs`: results against references. Per fixture PASS or FAIL with the worst offender, a pass rate per
  prefix (`block`, `inline`, `flex`, `grid`, `pos`, `display`, `units`, `form`), exit 1 on any failure, `--json`
  for the dashboard, `--verbose` for every off box, `--tol <px>` to change the tolerance.
- `run.sh`: ties them together.
- `run_web.mjs`: the same fixtures in a browser, laid out by a web template (about 40 s). Run it after a change to the layout code, the
  compiler or its flags: the native run cannot see a fault that only the wasm build has. `web_missing_fonts.txt` lists what cannot match there.
- `parity_view.gd`: lays out one fixture, for both runs.

## Add a fixture

1. Copy a small fixture in `fixtures/` to `<prefix>_<what>.html` (prefixes also in use: `float`, `ui`/`ui2`/`ui3` (game UI screens and patterns), `mix`, `ua`; an `<img>` can use `fixtures/img_40x30.png`, found through the document's base path in both Chrome and Godot; the prefix is the module the
   summary groups by). Keep the `<style>` block's `@font-face` and `html{...}` lines as they are.
2. Give every element that matters an `id`, keep the content in 600 px of height or less where you can, and prefer
   explicit sizes over anything platform specific (a control's UA size, scrollbars, `normal` line height unless that
   is the point).
3. `node chrome_dump.mjs <name>` writes the reference. Look at it: does Chrome do what you meant the fixture to test?
4. `run.sh <name>` against a Godot build, then commit the fixture and its reference together.

**Hyphenation.** Fixtures named `hyph_*` need Chrome's hyphenation dictionaries, which headless Chrome does not load from a fresh
profile (the component updater delivers them, and Playwright passes `--disable-component-update`). `chrome_dump.mjs` runs them in a
profile that holds `hyphen-data/`, copied from `CHROME_HYPHEN_DATA` or `~/.config/google-chrome/hyphen-data` (any Chrome that has
hyphenated a page once has it), waits until `hyphens: auto` breaks a word, and otherwise says how to supply the folder. Give the text of
these fixtures its own `lang` on the element (`<div lang="en">`): the view's root `lang` follows the game's locale, so a `lang` on `<html>`
would not be the one Chrome sees. Chrome's English dictionary is a newer build of the patterns this module ships (about two words in a
hundred hyphenate differently, `extraordinarily` among them), so a fixture takes its words and widths from where both agree.

**Classic scrollbars.** Every other fixture is dumped with `--hide-scrollbars` (Playwright's headless default), which gives a
scrollbar no room, so a scroll container's content is as wide as its box. Fixtures named `sb_*` are about scrollbars that do
take room (15 px in Chrome on Linux, 10 px with `scrollbar-width: thin`, `scrollbar-gutter`, `::-webkit-scrollbar`, the document's
own bar): `chrome_dump.mjs` takes them with the flag removed (`ignoreDefaultArgs`), and `godot_dump.gd` sets
`HtmlView.scrollbar_style` to classic for them. Overlay scrollbars, the default of `HtmlView`, take no room, which is what the
other fixtures compare.

## Framework compatibility (`fw_*`, task 660)

Does the CSS people already know run unmodified? `fixtures/frameworks/` holds the built CSS of Tailwind 4, Open Props, Pico and daisyUI
(versions, licences and how each was built: its `README.md`). Two things use it:

- **Components against Chrome.** `fixtures/fw_<framework>_<component>.html` (button, card, form, navbar, alert, grid; 24 fixtures) load a
  framework's CSS with `<link>` and are compared with Chrome like any other fixture (`run.sh fw_tailwind_card`). The font is forced to the
  parity face on every element (`*{font-family:Parity !important}`) because the frameworks name system fonts. Rebuild a framework's CSS
  after changing the classes a fixture uses (the build commands are in the folder's README), then `node chrome_dump.mjs <name>`.
- **What is dropped.** `frameworks_report.gd` loads each set (the fixtures' build of each framework, a wide Tailwind build with about 1400
  utility rules, and daisyUI in full) into a view and writes `get_css_warnings()` to `results/frameworks/<set>.json`;
  `frameworks_report.mjs` groups and counts it as Markdown tables:

```bash
godot --headless --path modules/html_ui/tests/parity -s res://frameworks_report.gd
node modules/html_ui/tests/parity/frameworks_report.mjs            # every set; or name sets; --json for a machine-readable list
```
