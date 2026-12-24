@tool
extends EditorPlugin
## Drives the editing leftovers of the HTML and CSS editors through real input in a windowed editor (tests/html_editing_leftovers/run.sh):
## the Edit and context menu entries, the fold shortcuts of the Source view, tag pair rename while typing, quote matching, the
## colours of a <script> body, a comment toggle across a "*/", and Go to Declaration on a component tag.
## Prints "[EDIT-TEST] ok|FAIL <what>" lines and "[EDIT-TEST] DONE"; EDIT_OUT=<dir> also saves screenshots, EDIT_SLOW=1 types slowly.

var out := OS.get_environment("EDIT_OUT")
var slow := OS.get_environment("EDIT_SLOW") == "1"
var failed := 0
var passed := 0
var shots := 0


func _enter_tree() -> void:
	if OS.get_environment("EDIT_TEST") != "":
		_run.call_deferred()


func _wait(seconds: float) -> void:
	await get_tree().create_timer(seconds).timeout


func _check(cond: bool, what: String) -> void:
	if cond:
		passed += 1
		print("[EDIT-TEST] ok ", what)
	else:
		failed += 1
		print("[EDIT-TEST] FAIL ", what)


func _shot(label: String) -> void:
	if out == "":
		return
	await _wait(0.6)
	shots += 1
	# In the looks run the name is the label alone, so a before and an after run line up.
	var name := label if OS.get_environment("EDIT_LOOKS") != "" else "%02d_%s" % [shots, label]
	OS.execute("import", ["-window", "root", "%s/%s.png" % [out, name]])


func _vp() -> Viewport:
	return EditorInterface.get_base_control().get_viewport()


func _find_all(node: Node, cls: String, found: Array) -> Array:
	if node.get_class() == cls:
		found.push_back(node)
	for child in node.get_children(true):
		_find_all(child, cls, found)
	# The Source and Styles docks of the UI screen are in the bottom panel (task 733); what is in them is still the screen's.
	if node.get_class() == "HtmlUIEditor":
		_find_all(node.get_source_dock(), cls, found)
		_find_all(node.get_styles_dock(), cls, found)
	return found


func _find_node(cls: String) -> Node:
	var found := _find_all(EditorInterface.get_base_control(), cls, [])
	return found[0] if not found.is_empty() else null


func _key(keycode: Key, ctrl := false, alt := false, shift := false, unicode := 0) -> void:
	for pressed in [true, false]:
		var ev := InputEventKey.new()
		ev.keycode = keycode
		ev.physical_keycode = keycode
		ev.unicode = unicode if pressed else 0
		ev.ctrl_pressed = ctrl
		ev.alt_pressed = alt
		ev.shift_pressed = shift
		ev.pressed = pressed
		_vp().push_input(ev)
	await _wait(0.35)


func _type(text: String) -> void:
	for ch in text:
		var code := ch.unicode_at(0)
		await _key(code - 32 if code >= 97 and code <= 122 else code, false, false, false, code)
		if slow:
			await _wait(0.25)


func _right_click(code: CodeEdit, line: int, col: int) -> void:
	var rect := code.get_rect_at_line_column(line, col + 1)
	var point := code.get_global_position() + Vector2(rect.position.x + 2, rect.position.y + rect.size.y / 2)
	for pressed in [true, false]:
		var ev := InputEventMouseButton.new()
		ev.button_index = MOUSE_BUTTON_RIGHT
		ev.position = point
		ev.global_position = point
		ev.pressed = pressed
		ev.button_mask = MOUSE_BUTTON_MASK_RIGHT if pressed else 0
		_vp().push_input(ev)
		await _wait(0.1)
	await _wait(0.4)


func _caret_at(code: CodeEdit, needle: String, add := 0) -> void:
	code.deselect()
	for l in code.get_line_count():
		var c := code.get_line(l).find(needle)
		if c >= 0:
			code.set_caret_line(l)
			code.set_caret_column(c + add)
			code.grab_focus()
			return
	push_error("no line with " + needle)


func _line_of(code: CodeEdit, needle: String) -> int:
	for l in code.get_line_count():
		if code.get_line(l).contains(needle):
			return l
	return -1


func _behaviour(code: CodeEdit) -> Object:
	for c in code.get_children(true):
		if c.get_class() == "HtmlCodeEditor":
			return c
	return null


func _color_at(code: CodeEdit, line: int, col: int) -> Color:
	var colors := code.syntax_highlighter.get_line_syntax_highlighting(line)
	var color := Color.BLACK
	for key in colors.keys():
		if key > col:
			break
		color = colors[key]["color"]
	return color


# The popup of the script editor's Edit menu.
func _edit_popup() -> PopupMenu:
	for mb in _find_all(EditorInterface.get_script_editor(), "MenuButton", []):
		if mb.text == "Edit" and mb.is_visible_in_tree():
			return mb.get_popup()
	return null


func _hide_popups() -> void:
	for p in _find_all(EditorInterface.get_base_control(), "PopupMenu", []):
		if p.visible:
			p.hide()
	await _wait(0.3)


func _item(popup: PopupMenu, text: String) -> int:
	for i in popup.item_count:
		if popup.get_item_text(i) == text:
			return i
	return -1


func _visible_popup_with(text: String) -> PopupMenu:
	for p in _find_all(EditorInterface.get_base_control(), "PopupMenu", []):
		if p.visible and _item(p, text) >= 0:
			return p
	return null


# Selects the tab of the script editor that holds this file.
func _open_tab(path: String) -> void:
	var list := _find_all(EditorInterface.get_script_editor(), "ItemList", [])
	for l in list:
		for i in l.item_count:
			if path.get_file() in l.get_item_text(i):
				l.select(i)
				l.item_selected.emit(i)
				await _wait(0.8)
				return


func _script_code() -> CodeEdit:
	return EditorInterface.get_script_editor().get_current_editor().get_base_editor() as CodeEdit


func _run() -> void:
	await _wait(9.0)
	get_window().size = Vector2i(1600, 1000)
	if OS.get_environment("EDIT_CLIP") != "":
		await _clip()
		print("[EDIT-TEST] DONE")
		get_tree().quit(0)
		return
	if OS.get_environment("EDIT_LOOKS") != "":
		await _looks()
		print("[EDIT-TEST] DONE")
		await _wait(1.0)
		get_tree().quit(0)
		return
	await _scenario()
	print("[EDIT-TEST] passed ", passed, " failed ", failed)
	print("[EDIT-TEST] DONE")
	await _wait(1.0)
	get_tree().quit(1 if failed > 0 else 0)


func _scenario() -> void:
	EditorInterface.set_main_screen_editor("Script")
	await _wait(1.5)
	await _script_tab()
	await _css_toggle()
	await _source_view()


# ---- The script editor's text tab: Edit menu, context menu, shortcuts ----

func _script_tab() -> void:
	await _open_tab("res://page.html")
	var code := _script_code()
	_check(code.get_line_count() > 5 and _behaviour(code) != null, "page.html is open in the script editor with the HTML editing behaviour")
	if _behaviour(code) == null:
		return
	code.grab_focus()

	# The Edit menu has the entries, and they are on for an HTML file.
	var popup := _edit_popup()
	_check(popup != null, "the script editor has an Edit menu")
	if popup == null:
		return
	var toggle := _item(popup, "Toggle Comment")
	var jump := _item(popup, "Jump to Matching Bracket or Tag")
	_check(toggle >= 0 and jump >= 0, "Edit has Toggle Comment and Jump to Matching Bracket or Tag")
	var mb: MenuButton = null
	for b in _find_all(EditorInterface.get_script_editor(), "MenuButton", []):
		if b.get_popup() == popup:
			mb = b
	_caret_at(code, "<p>One</p>", 5)
	mb.show_popup()
	await _wait(0.5)
	_check(not popup.is_item_disabled(toggle) and not popup.is_item_disabled(jump), "the entries are enabled in an HTML file")
	await _shot("edit_menu")
	popup.id_pressed.emit(popup.get_item_id(toggle))
	popup.hide()
	await _wait(0.4)
	var line := _line_of(code, "One")
	_check(code.get_line(line).strip_edges() == "<!-- <p>One</p> -->", "Edit > Toggle Comment comments the line: '%s'" % code.get_line(line).strip_edges())
	await _shot("edit_toggled")
	code.grab_focus()
	await _key(KEY_K, true)
	_check(code.get_line(line).strip_edges() == "<p>One</p>", "Ctrl+K takes it off again: '%s'" % code.get_line(line).strip_edges())

	# Jump to Matching from the menu: <p> to </p>.
	_caret_at(code, "<p>One</p>", 2)
	mb.show_popup()
	await _wait(0.4)
	popup.id_pressed.emit(popup.get_item_id(jump))
	popup.hide()
	await _wait(0.4)
	_check(code.get_caret_line() == line and code.get_caret_column() == code.get_line(line).find("</p>") + 2, "Edit > Jump to Matching goes from <p> to </p> (col %d)" % code.get_caret_column())
	_caret_at(code, "<p>One</p>", 2)
	await _key(KEY_M, true, false, true)
	_check(code.get_caret_column() == code.get_line(line).find("</p>") + 2, "Ctrl+Shift+M does the same")

	# The context menu.
	await _right_click(code, line, 6)
	var ctx := _visible_popup_with("Toggle Comment")
	_check(ctx != null, "the context menu has Toggle Comment")
	if ctx != null:
		_check(_item(ctx, "Jump to Matching Bracket or Tag") >= 0 and _item(ctx, "Reformat Code") >= 0, "... and Jump to Matching and Reformat Code")
		await _shot("context_menu")
		ctx.id_pressed.emit(ctx.get_item_id(_item(ctx, "Toggle Comment")))
		ctx.hide()
		await _wait(0.4)
		_check(code.get_line(line).strip_edges() == "<!-- <p>One</p> -->", "Toggle Comment from the context menu works")
		code.grab_focus()
		await _key(KEY_K, true)

	# Folding: Alt+F folds the element the caret line opens.
	_caret_at(code, "<ul>", 2)
	await _key(KEY_F, false, true)
	_check(code.is_line_folded(_line_of(code, "<ul>")), "Alt+F folds <ul> (script editor)")
	await _key(KEY_F, false, true)
	_check(not code.is_line_folded(_line_of(code, "<ul>")), "... and unfolds it")


# ---- A comment toggle across a */ ----

func _css_toggle() -> void:
	await _open_tab("res://style.css")
	var code := _script_code()
	code.grab_focus()
	var original := code.text
	code.select(0, 0, 3, 5)
	await _key(KEY_K, true)
	var commented := code.text
	_check(commented.contains("/* } /* edge *\\/ */") and commented.contains("/* .box { color: blue; } /* note *\\/ */"), "a selection across comments comments each line and escapes the inner */")
	await _shot("css_commented")
	code.select(0, 0, 3, 5)
	await _key(KEY_K, true)
	_check(code.text == original, "the same keys take it off again, byte for byte")


# ---- The UI screen's Source view ----

func _source_code() -> CodeEdit:
	var screen := _find_node("HtmlUIEditor")
	if screen == null:
		return null
	screen.show_source(true)
	for e in _find_all(EditorInterface.get_base_control(), "CodeEdit", []):
		if e.is_visible_in_tree() and e.text.contains("inventory-slot"):
			return e
	return null


# Shows ui.html (a copy of page.html the script editor has not open) in the UI screen.
func _show_in_ui_screen() -> void:
	EditorInterface.set_main_screen_editor("UI")
	EditorInterface.edit_resource(load("res://ui.html"))
	await _wait(2.5)
	# Source is a tab of the bottom panel (task 733).
	_find_node("HtmlUIEditor").show_source(true)
	await _wait(1.0)


func _source_view() -> void:
	await _show_in_ui_screen()
	var code := _source_code()
	_check(code != null, "the UI screen shows ui.html in its Source view")
	if code == null:
		return
	var behaviour := _behaviour(code)
	code.grab_focus()

	# Fold shortcuts.
	_caret_at(code, "<ul>", 2)
	await _key(KEY_F, false, true)
	_check(code.is_line_folded(_line_of(code, "<ul>")), "Alt+F folds <ul> in the Source view")
	await _shot("source_folded")
	await _key(KEY_F, false, true)
	_check(not code.is_line_folded(_line_of(code, "<ul>")), "Alt+F unfolds it")

	# Context menu entries.
	await _right_click(code, _line_of(code, "<p>One</p>"), 6)
	var ctx := _visible_popup_with("Toggle Comment")
	_check(ctx != null, "the Source view's context menu has Toggle Comment")
	if ctx != null:
		for text in ["Jump to Matching Bracket or Tag", "Fold/Unfold Line", "Fold All Lines", "Unfold All Lines", "Reformat Code"]:
			_check(_item(ctx, text) >= 0, "... and %s" % text)
		var names := []
		for i in ctx.item_count:
			names.push_back(ctx.get_item_text(i))
		print("[EDIT-TEST] items: ", names)
		await _shot("source_context_menu")
		ctx.id_pressed.emit(ctx.get_item_id(_item(ctx, "Fold All Lines")))
		ctx.hide()
		await _wait(0.4)
		_check(code.is_line_folded(_line_of(code, "<div")), "Fold All Lines folds the div")
		await _shot("source_fold_all")
		code.scroll_vertical = 0 # The dock is short: line 0 must be on screen to be clicked.
		await _wait(0.2)
		await _right_click(code, 0, 2)
		ctx = _visible_popup_with("Unfold All Lines")
		if ctx != null:
			ctx.id_pressed.emit(ctx.get_item_id(_item(ctx, "Unfold All Lines")))
			ctx.hide()
			await _wait(0.4)
		_check(not code.is_line_folded(_line_of(code, "<div")), "Unfold All Lines opens it again")
	code.grab_focus()

	# Tag pair rename while typing.
	var html_before := code.text
	_caret_at(code, "<li>a", 3)
	await _shot("tag_pair_before")
	await _type("x")
	await _shot("tag_pair_typed")
	_check(code.text.contains("<lix>a</lix>"), "typing x in <li> renames </li> too")
	await _type("yz")
	_check(code.text.contains("<lixyz>a</lixyz>"), "typing more keeps them together")
	await _key(KEY_BACKSPACE)
	await _key(KEY_BACKSPACE)
	await _key(KEY_BACKSPACE)
	_check(code.text == html_before, "Backspace takes them back, the text is as it was")
	_caret_at(code, "</li>", 4)
	await _type(" ")
	_check(code.text.contains("<li>a</li >") or code.text.contains("</li >"), "a space ends the name: only the end tag changes")
	await _key(KEY_BACKSPACE)
	await _type("s")
	_check(code.text.contains("<lis>a</lis>"), "typing at the end of an end tag renames the start tag")
	code.undo()
	_check(code.text.contains("<li>a</li>"), "one undo takes back both tags")
	code.text = html_before
	await _wait(0.5)

	# Quote matching.
	_caret_at(code, 'title="hi"', 10)
	await _wait(0.4)
	var info: Dictionary = behaviour.get_match_info()
	_check(info.kind == "quote" and info.matched, "the caret after \"hi\" matches the quotes: %s" % str(info))
	await _shot("quote_match")
	await _key(KEY_M, true, false, true)
	_check(code.get_caret_column() == code.get_line(code.get_caret_line()).find('"hi"'), "Ctrl+Shift+M goes to the opening quote (col %d)" % code.get_caret_column())

	# A <script> body is coloured.
	var js := _line_of(code, '"title"')
	var text_color := _color_at(code, js, 0)
	var string_color := _color_at(code, js, code.get_line(js).find('"title"') + 1)
	var number_color := _color_at(code, js, code.get_line(js).find("3"))
	var keyword_color := _color_at(code, js, code.get_line(js).find("true"))
	_check(string_color != number_color and number_color != keyword_color and string_color != keyword_color, "the <script> body has its own colours for strings, numbers and keywords")
	await _shot("script_colours")

	# Go to Declaration on a component tag opens its template.
	code.grab_focus()
	_caret_at(code, "<inventory-slot>", 5)
	await _key(KEY_B, true)
	await _wait(1.0)
	var opened := EditorInterface.get_script_editor().get_current_editor()
	var path: String = opened.get_meta("path", "") if opened != null else ""
	var component_open := false
	for e in EditorInterface.get_script_editor().get_open_script_editors():
		var c := e.get_base_editor() as CodeEdit
		if c != null and c.text.contains('class="slot"'):
			component_open = true
	_check(component_open, "Ctrl+B on <inventory-slot> opens components/inventory-slot.html")
	await _shot("component_declaration")


# ---- The looks: the same steps with no checks, so an editor without the features can be shot for the "before" ----

func _edit_button() -> MenuButton:
	for mb in _find_all(EditorInterface.get_script_editor(), "MenuButton", []):
		if mb.text == "Edit" and mb.is_visible_in_tree():
			return mb
	return null


func _looks() -> void:
	EditorInterface.set_main_screen_editor("Script")
	await _wait(1.5)
	await _open_tab("res://page.html")
	var code := _script_code()
	code.grab_focus()
	var line := _line_of(code, "<p>One</p>")
	_caret_at(code, "<p>One</p>", 5)
	var mb := _edit_button()
	if mb != null:
		mb.show_popup()
		await _shot("edit_menu")
		mb.get_popup().hide()
	await _right_click(code, line, 6)
	await _shot("context_menu")
	await _hide_popups()
	code.grab_focus()
	_caret_at(code, "<ul>", 2)
	await _key(KEY_F, false, true)
	await _shot("script_tab_fold")
	await _key(KEY_F, false, true)

	await _open_tab("res://style.css")
	code = _script_code()
	code.grab_focus()
	code.select(0, 0, 3, 5)
	await _key(KEY_K, true)
	await _shot("css_toggle")
	await _key(KEY_K, true)

	await _show_in_ui_screen()
	code = _source_code()
	if code == null:
		print("[EDIT-TEST] the UI screen has no Source view here (HtmlUIEditor: ", _find_node("HtmlUIEditor"), ")")
		await _shot("ui_screen_missing")
		return
	code.grab_focus()
	await _right_click(code, _line_of(code, "<p>One</p>"), 6)
	await _shot("source_context_menu")
	await _hide_popups()
	code.grab_focus()
	_caret_at(code, "<ul>", 2)
	await _key(KEY_F, false, true)
	await _shot("source_fold")
	await _key(KEY_F, false, true)
	_caret_at(code, 'title="hi"', 10)
	await _wait(0.4)
	await _shot("quote_match")
	# The script body.
	_caret_at(code, '"title"', 0)
	code.set_caret_line(code.get_line_count() - 1)
	await _shot("script_colours")
	# Tag pair rename while typing (the clip).
	_caret_at(code, "<li>a", 3)
	await _wait(0.8)
	await _shot("tag_pair_before_typing")
	await _type("xyz")
	await _wait(0.8)
	await _shot("tag_pair_typed")
	for i in 3:
		await _key(KEY_BACKSPACE)
		if slow:
			await _wait(0.25)
	await _wait(0.8)
	await _shot("tag_pair_back")


# The clip: tag pair rename while typing, in the UI screen's Source view (EDIT_CLIP=1, with EDIT_SLOW=1 for the video).
func _clip() -> void:
	await _show_in_ui_screen()
	var code := _source_code()
	if code == null:
		return
	code.grab_focus()
	_caret_at(code, "<li>a", 3)
	await _wait(1.5)
	await _type("xyz")
	await _wait(1.5)
	for i in 3:
		await _key(KEY_BACKSPACE)
		await _wait(0.3)
	await _wait(1.0)
	# The end tag leads this time.
	_caret_at(code, "<li>b</li>", 9)
	await _wait(1.0)
	await _type("qq")
	await _wait(1.5)
	code.undo()
	await _wait(1.5)
