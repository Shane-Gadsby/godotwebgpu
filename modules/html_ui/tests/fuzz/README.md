# Fuzzing html_ui

Five targets feed random bytes to the parts of the module that read content the game did not write, and to the editor's text tools:

| target | what runs |
|---|---|
| `html` | `html_parse_document` and `html_parse_fragment` (lexbor and our conversion to the DOM), serialise, parse again, edits through the DOM API |
| `css` | the tokenizer, `css_parse_stylesheet`, `css_parse_declaration_list`, `css_parse_selector_list`, a `CssStyleSheet` resource re-parsed as its source changes |
| `cascade` | parse a page and a stylesheet, `StyleEngine::update`, computed values, then random DOM edits (attributes, state bits, new and removed elements, inline styles, animation time, viewport size) with an update after each |
| `layout` | a whole `HtmlView`: load, style, layout, display list, canvas items, then random edits through the script API, clicks, scrolling, focus, resizes and frames |
| `text` | the editor's text tools on half-typed text (task 619): a page and a style sheet that random edits are typed into (snippets, characters, cuts, copies of a piece), and after every edit completion, hover, Reformat Code (whole file and some lines), Emmet, typing a bracket or a quote, Enter, Comment, tag renames, find usages and rename across both files, and the patchers of the panes (CSS declarations and rules, style lists, keyframes, HTML attributes and elements). Checked: no crash or leaked object, every range and edit inside the text and edits that do not overlap, carets inside the new text, Reformat Code changes white space only and its output formats to itself |

The structured targets (`cascade`, `layout` and `text`) read `html 0x1F css 0x1F ops` (the page, the stylesheet, and bytes that are a viewport size and a list of edits).
`html` and `css` use the first two parts as two inputs of their own. After every input the targets check that the run left no object
behind in the ObjectDB (the module's process-wide caches excepted), so a leak is a finding like a crash.

## Three ways to run the same functions (`tests/test_html_ui_fuzz.h`)

1. **In the test suite**, any compiler: `[HtmlUI][Fuzz] replay the regression corpus` runs every file of `corpus/regression` through
   all five targets (what past fuzzing found, plus hand-made worst cases from `make_pathological.py`: 3000 nested divs, a selector
   chain against a deep tree, 100 nested blocks, `1e777777777px`, a billion-pixel font). `replay the seed corpus` does the same for
   `corpus/seed`, made by `make_seeds.py` from the parity fixtures when it exists.
2. **Under libFuzzer**, with an engine built for it (clang):

   ```
   scons platform=linuxbsd target=editor tests=yes use_llvm=yes linker=mold use_asan=yes use_ubsan=yes optimize=debug \
       html_ui_fuzz=yes modules_enabled_by_default=no module_html_ui_enabled=yes module_freetype_enabled=yes \
       module_text_server_fb_enabled=yes module_svg_enabled=yes module_regex_enabled=yes module_gdscript_enabled=yes \
       module_zip_enabled=yes module_jpg_enabled=yes module_webp_enabled=yes vulkan=no opengl3=no x11=no wayland=no \
       alsa=no pulseaudio=no dbus=no speechd=no fontconfig=no udev=no libdecor=no accesskit=no dlss=no webgpu=no deprecated=no
   modules/html_ui/tests/fuzz/run.sh <that binary> 900          # 15 minutes each, all five at once, five cores
   modules/html_ui/tests/fuzz/run.sh <that binary> 600 layout   # one target
   ```

   `html_ui_fuzz=yes` instruments this module and lexbor for coverage and links libFuzzer's driver without its `main()`; the
   `[Fuzz] run` test case starts the driver (`LLVMFuzzerRunDriver`) on the target named by `HTML_UI_FUZZ`. Use a separate checkout or
   worktree for this build: a sanitiser build shares object files with the normal one. Leave the symbol table in (the scratch tree
   used for the first runs removed the `-s` the linker gets without `debug_symbols=yes`), or the stack traces have no names.
   `lsan.supp` and `ubsan.supp` silence the engine's own start-up allocations and the benign narrowing in third-party code.
3. **One input**: `run_target(TARGET_LAYOUT, data, size)` from a unit test, as the regression tests do.

## A finding

libFuzzer writes `crash-*`, `timeout-*`, `leak-*` or `oom-*` next to the run. Fix the cause, then keep the input: copy it into
`corpus/regression/<what_it_was>` (so every test run replays it) and, when it can be said in a few lines, add a test to
`test_html_ui_fuzz.h` under "What fuzzing found". The run script's seed corpus and each target's working corpus are not committed.
