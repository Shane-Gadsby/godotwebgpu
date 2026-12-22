# Braced GDScript (`.gdb`)

`.gdb` files are GDScript written with `{ }` blocks (plus `//` comments, `else if`, `c ? a : b`, arrow lambdas),
loaded by the same `GDScriptLanguage`. The tokenizer translates braces into the `COLON`/`NEWLINE`/`INDENT`/`DEDENT`
tokens the parser already reads (`gdscript_tokenizer_braces.cpp`); everything after it is shared. User and developer
docs: `docs/braced_gdscript/` (start with `internals.md`). One formatter (`gdscript_formatter.cpp`) serves the editor's
Reformat Code, `--gdscript-format`, `--gdscript-convert`, `--gdscript-format-server` and the language server. Every
upstream change to these files is tagged `// GDB`. Rules that cost time:

- Any `get_extension() == "gd"` in `modules/gdscript` must be `GDScriptLanguage::is_gdscript_path()`, or `.gdb` scripts
  silently miss that code path.
- Test headers are compiled from `tests/test_main.cpp` without the module's defines, so a braced test checks for brace
  mode at run time (`GDScriptFormatter::get_braces_grammar_version()`), not with `#ifdef GDSCRIPT_BRACES_ENABLED`.
- A change to the block-or-dictionary rule or the braced spellings bumps `GDScriptFormatter::BRACES_GRAMMAR_VERSION` and
  the Rider plugin's `GdbPsiLexer.GRAMMAR_VERSION` (and the tree-sitter grammar), which mirror it.
- The New Script dialog lists each source format as its own language (`EditorLanguage::get_source_format_name()`):
  `tests/braced_gdscript/script_dialog/run.sh` drives it under Xvfb.
- Test with `tests/braced_gdscript/run.sh` (`--quick` for two minutes); web templates must be built from this tree for
  the `braced_gdscript` smoketest scene. Editor plugins live in `../godot-gdb-rider`, `../godot-gdb-vscode` and
  `../godot-gdb-tree-sitter`.
