# html_ui: native HTML + CSS UI for Godot

The plan and its reasoning are the board doc `html-css-ui-recommendation` (`pb doc html-css-ui-recommendation`).
This file is the working contract for the people (and agents) building it.

## Decisions taken (recommended defaults from the plan)

- D1: native C++, no Rust. lexbor (C, Apache-2.0) parses HTML only; the CSS tokenizer/parser is ours (CSS Syntax 3),
  because the editor needs exact source spans.
- D2: module `html_ui`; node `HtmlView` (a Control); resources `HtmlDocument` (`.html`) and `CssStyleSheet` (`.css`);
  element handle `HtmlElement` (RefCounted: view + node id + generation); event object `HtmlEvent`; slot tag
  `<godot-slot name="...">`; handler attribute `on:click="_method"` (any event type after `on:`).
- D3: tables and floats later (`display: table` lays out as block).
- D4: no GDScript parser changes in v1.
- D5: fork-only for now, but kept self-contained in this module plus small tagged hooks.

## Pipeline

```
.html text --lexbor--> Dom (dom/)            .css text --css_parser--> CssStyleSheetData (css/)
                 \______________________ StyleEngine (style/) _____________/
                                         | StyleResult (ComputedStyle per element)
                                     LayoutEngine (layout/) -> LayoutTree (boxes, lines, text fragments)
                                         |
                              build_display_list (paint/) -> DisplayList -> canvas items (view/)
```

`HtmlView` (view/) owns one `Dom`, `StyleEngine`, `StyleResult`, `LayoutTree`, `DisplayList`. Each frame where something
is dirty it runs style -> layout -> paint in that order, only the stages that are dirty. Input events are hit-tested
against the LayoutTree and dispatched through the DOM (capture, target, bubble).

## Contract headers

These are shared between work packages. Change one only by asking the lead (say what and why in your report); adding a
field you also fill is fine.

- `dom/html_dom.h` (Dom), `css/css_types.h` (tokens, AST, selectors), `style/computed_style.h` (ComputedStyle),
  `style/style_engine.h`, `layout/layout_tree.h`, `paint/display_list.h`.

## Work packages and file ownership

| Package | Owns |
|---|---|
| parse | `thirdparty/lexbor/` (HTML subset only), `lexbor.SCsub`, `dom/*.cpp`, `dom/html_parser.{h,cpp}`, `css/css_parser.cpp`, `css/selectors.cpp` |
| style | `style/*.cpp`, `style/properties.json`, `style/css_properties_gen.py`, `style/ua_stylesheet.css`, `style/*_values*.{h,cpp}` |
| flow | `layout/layout_engine.cpp`, `layout/box_tree.cpp`, `layout/block_layout.cpp`, `layout/inline_layout.cpp`, `layout/positioned_layout.cpp`, `layout/font_resolver.cpp`, `layout/layout_tree.cpp` |
| flexgrid | `layout/flex_layout.cpp`, `layout/grid_layout.cpp` |
| view | `register_types.cpp`, `view/*`, `paint/*`, `doc_classes/*` |
| parity | `tests/` (the Chrome geometry harness, fixtures, runners) |
| editor | `editor/*` (later round) |

## Rules

- Godot conventions (CLAUDE.md at the repo root): `memnew`, `Vector`/`HashMap`/`LocalVector`, `ERR_FAIL_*`, no STL in
  engine code, no exceptions. Namespace `HtmlUI` for internals; exposed classes are Godot classes without a namespace.
- Every new source file gets Godot's licence header: run `python misc/scripts/copyright_headers.py <files>`.
- Build: `/mnt/109313D2109313D2/godot-editors/godotwebgpu-wt/build-editor.sh <your worktree>` (niced, ccache-shared, ~30 s
  when little changed). Never run scons in the main checkout `/mnt/109313D2109313D2/godot-editors/godotwebgpu`.
- Tests: headless GDScript, `bin/godot.linuxbsd.editor.x86_64 --headless --path modules/html_ui/tests/project -s <script>`.
  Run only the tests for what you changed.
- Units are CSS px; 1 CSS px = 1 Control px (the view's own scale handles DPI later).

## Layout dump (parity harness format)

`HtmlView.dump_layout()` and `LayoutTree::dump()` return, and the Chrome side of the harness produces, this shape:

```
{ "viewport": [w, h],
  "boxes": [ { "path": "html>body>div:nth-child(2)", "id": "x", "tag": "div",
               "x": 0, "y": 0, "w": 100, "h": 20,          // border box, view/page space (no scroll)
               "text": [[x, y, w, h], ...] } ] }        // text fragments (Chrome: Range.getClientRects per text node)
```

`path` is tag names with `:nth-child(n)` from `html` down; elements only, in tree order; `display: none` elements
omitted. Comparison: each element's border box within 0.5 px.
