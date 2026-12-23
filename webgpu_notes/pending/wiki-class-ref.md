# Wiki class reference generator (board task 172)

`modules/html_ui/docs/make_wiki_class_ref.py` rewrote text it should not have touched, because the wiki pages had been edited by hand and the generator lost information. It now reproduces the wiki pages from the class XML, and `--check` says when they drift.

What was wrong in the generator:

- Code blocks lost their indentation (every line was stripped), so GDScript examples came out flat.
- Every line of a description ran into the next one as one Markdown paragraph, and a list had no blank line before it or after it. Each line is a paragraph now, a run of `- ` lines is a list.
- `[kbd]` was left as text; `[member ProjectSettings.html_ui/...]` (a slash) was not recognised.
- A link in the text of another link (`[url=..]Foo[/url]`) and class names inside `[code]` were turned into class links again, which made `` `Array[HtmlElement](HTML-CSS-UI-Class-HtmlElement)` ``.
- `[enum Key]`, `[enum Error]` and `[constant ERR_PARSE_ERROR]` (engine names) became links to anchors that do not exist on the page; they are code now. Constants inside an enum had no anchor, so `[constant X]` into an enum was broken: they have one now.
- An enum of an engine class (`Control.FocusMode`, `Control.MouseFilter`) was printed as code; it links to the engine class reference now (the wiki had that by hand for `mouse_filter` only).
- `overrides=` members came out as "No description." (doctool keeps no text on them). They say which class they override. The mouse input text that had been typed in by hand under `HtmlScreenStack.mouse_filter` is in the class description in the XML (task 593), so the page has it there.
- The `experimental` flag on classes, methods, properties, signals and constants was dropped; the pages say so now (one line per member).
- Raw `<tag>` and `&entity;` in the text outside code would have been read as HTML by Markdown; they are escaped.
- `get_selected_text() const` in the wiki was a hand edit: the XML (and the C++, `String HtmlView::get_selected_text()`) has no `const`.

New: `python3 modules/html_ui/docs/make_wiki_class_ref.py --check [wiki folder]` prints what differs (or is missing or stale) and exits 1; the run also fails on a link in the pages to an anchor no page has. The wiki folder defaults to `../godotwebgpu.wiki`. The agent guide (section 11) and `modules/html_ui/CLAUDE.md` mention it.

For the lead: after the merge, `--check` in the main tree must pass against the wiki; run it again after any class XML change. Worth adding to CI/the merge checklist if the wiki is checked out there.

If the "Experimental" lines on the wiki pages are not wanted, drop the `experimental()` calls and the two constant lines in `write_class`.
