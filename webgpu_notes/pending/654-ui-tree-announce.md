# ui-tree announces its in-place edits (follow-up to task 654)

What was wrong: the kit's `ui-tree` writes into the Dictionaries the game bound with `bind:attr.nodes="items"` (`expanded`, `checked`, an edited cell, an
`id` it makes up). It only told its own model (`host.notify_changed("")`), so the page's other bindings of `items` kept showing the old value and the
debug detector from 654 warned ("its value changed without a notify_changed"). `kits/game_ui/tests/test_kit.gd` `test_tree_edits_a_cell_in_place` failed on it.

The fix: a new `HtmlElement.notify_bound_changed(attribute = "")`. It marks what the element's `bind:attr.<attribute>` bindings read as changed (their
dependency paths, with the row indexes filled in), so the page's other bindings of that data update and the debug check compares against the new value.
Empty attribute: every attribute binding on the element. `ui-tree` calls it after each write into the data (`_data_changed()`): expand, collapse,
expand all, a path opened by `_show`, `*`, set_checked, an edit, and ids it makes up. No game has to do anything. No other kit component writes into
attribute-fed data (ui-meter, ui-rebind only read).

Tests: `[HtmlUI][SelfNotify]` "a component's in-place edit of the data it was handed is announced with notify_bound_changed()" (with a control: the same
edit unannounced warns and leaves the page stale); the kit test above.

Docs site and wiki: add `HtmlElement.notify_bound_changed` to the class page (generated from the XML) and a line in the data binding manual page
that a component editing handed-in data announces it with it.

Agent guide: section 3 bullet (after "Do not call notify_changed() from something a binding reads") and the ui-tree Data bullet are updated. Known
cliffs list: untouched.
