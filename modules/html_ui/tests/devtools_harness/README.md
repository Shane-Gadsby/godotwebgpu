# DevTools harness

`run.sh` drives the debugger tab of a real editor (windowed, under Xvfb) against a running game, the way a user does: the Styles
pane (an emptied rule stays listed, an ancestor's style attribute is edited from its Inherited section), undo and redo through the
editor's own `EditorUndoRedoManager` (Ctrl+Z, Ctrl+Shift+Z), the Computed pane (filter, a property's declarations, a click goes to the
rule) and the game's own copy of a sheet drifting from the file. Each check prints `[DEVTOOLS-TEST] PASS|FAIL <name>`; the exit code is
the number of failures. It runs on a scratch copy of `devtools_harness/project`, because the edits write its files.

    modules/html_ui/tests/devtools_harness/run.sh [editor binary]

`PACE=3` slows every step down and shows a pointer; `RECORD=out.mp4` records the display (H.264). The unit tests for the same code are
`--test-case="*[HtmlUI][Tooling][EditorTools]*"` (`test_html_ui_devtools_panes.h`).
