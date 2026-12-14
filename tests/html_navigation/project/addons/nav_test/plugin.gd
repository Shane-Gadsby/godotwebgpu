@tool
extends EditorPlugin
## Drives go to declaration, find usages and rename through real input in a windowed editor (tests/html_navigation/run.sh).
## Prints "[NAV-TEST] ok|FAIL <what>" lines and "[NAV-TEST] DONE"; with NAV_OUT set it also writes screenshots there.

var out := OS.get_environment("NAV_OUT")
var failed := 0
var passed := 0


func _enter_tree() -> void:
	if OS.get_environment("NAV_TEST") != "":
		_run.call_deferred()


func _wait(seconds: float) -> void:
	await get_tree().create_timer(seconds).timeout


func _check(cond: bool, what: String) -> void:
	if cond:
		passed += 1
		print("[NAV-TEST] ok ", what)
	else:
		failed += 1
		print("[NAV-TEST] FAIL ", what)


func _shot(name: String) -> void:
	if out == "":
		return
	await _wait(0.7)
	OS.execute("import", ["-window", "root", "%s/%s.png" % [out, name]])


func _editor() -> Object:
	return EditorInterface.get_script_editor().get_current_editor()


func _code() -> CodeEdit:
	return _editor().get_base_editor() as CodeEdit


func _path() -> String:
	var nav := _nav(_code())
	return nav.get_file_path() if nav != null else ""


func _nav(ce: CodeEdit) -> Object:
	for c in ce.get_children(true):
		if c.get_class() == "HtmlCodeNavigation":
			return c
	return null


func _find(ce: CodeEdit, needle: String, nth := 0) -> Vector2i:
	# (line, column) of the n-th occurrence of needle.
	var seen := 0
	for l in ce.get_line_count():
		var from := 0
		while true:
			var c := ce.get_line(l).find(needle, from)
			if c < 0:
				break
			if seen == nth:
				return Vector2i(l, c)
			seen += 1
			from = c + 1
	return Vector2i(-1, -1)


func _caret_at(ce: CodeEdit, needle: String, inside := 1, nth := 0) -> void:
	var p := _find(ce, needle, nth)
	ce.deselect()
	ce.set_caret_line(p.x)
	ce.set_caret_column(p.y + inside)
	ce.grab_focus()


func _vp() -> Viewport:
	return EditorInterface.get_base_control().get_viewport()


func _key(keycode: Key, ctrl := false, alt := false, shift := false) -> void:
	for pressed in [true, false]:
		var ev := InputEventKey.new()
		ev.keycode = keycode
		ev.physical_keycode = keycode
		ev.ctrl_pressed = ctrl
		ev.alt_pressed = alt
		ev.shift_pressed = shift
		ev.pressed = pressed
		_vp().push_input(ev)
	await _wait(0.4)


func _point(ce: CodeEdit, line: int, col: int) -> Vector2:
	var r := ce.get_rect_at_line_column(line, col + 1)
	return ce.get_global_position() + Vector2(r.position.x + 2, r.position.y + r.size.y / 2)


func _hover(ce: CodeEdit, line: int, col: int, ctrl := true) -> void:
	var ev := InputEventMouseMotion.new()
	ev.position = _point(ce, line, col)
	ev.global_position = ev.position
	ev.ctrl_pressed = ctrl
	_vp().push_input(ev)
	await _wait(0.3)


func _ctrl_click(ce: CodeEdit, line: int, col: int) -> void:
	await _hover(ce, line, col)
	var ev := InputEventMouseButton.new()
	ev.button_index = MOUSE_BUTTON_LEFT
	ev.position = _point(ce, line, col)
	ev.global_position = ev.position
	ev.ctrl_pressed = true
	ev.pressed = true
	ev.button_mask = MOUSE_BUTTON_MASK_LEFT
	_vp().push_input(ev)
	await _wait(0.05)
	var up := ev.duplicate() as InputEventMouseButton
	up.pressed = false
	up.button_mask = 0
	_vp().push_input(up)
	await _wait(0.6)


func _find_node(cls: String) -> Node:
	var found := EditorInterface.get_base_control().find_children("*", cls, true, false)
	return found[0] if not found.is_empty() else null


func _editor_for(path: String) -> Object:
	for e in EditorInterface.get_script_editor().get_open_script_editors():
		var n := _nav(e.get_base_editor())
		if n != null and n.get_file_path() == path:
			return e
	return null


func _run() -> void:
	await _wait(9.0)
	EditorInterface.set_main_screen_editor("Script")
	await _wait(1.5)
	await _scenario()
	print("[NAV-TEST] passed ", passed, " failed ", failed)
	print("[NAV-TEST] DONE")
	await _wait(1.0)
	get_tree().quit(1 if failed > 0 else 0)


func _scenario() -> void:
	var ce := _code()
	_check(_path() == "res://style.css", "the editor opened style.css first")
	var nav := _nav(ce)
	_check(nav != null, "the code editor has the navigation behaviour")
	if nav == null:
		return

	# A. Ctrl+B on var(--brand): one declaration, in this file.
	_caret_at(ce, "var(--brand)", 7)
	await _key(KEY_B, true)
	_check(ce.has_selection() and ce.get_selected_text() == "--brand" and ce.get_selection_from_line() == 0, "Ctrl+B on var(--brand) selects the --brand declaration on line 1")
	await _shot("goto_custom_property")

	# B. Ctrl+hover underlines a name that has somewhere to go; Ctrl+click goes there.
	var anim := _find(ce, "pulse 1s")
	await _hover(ce, anim.x, anim.y + 2)
	_check(nav.is_hover_active() and nav.get_hover_text() == "pulse", "Ctrl+hover over pulse underlines it (got '%s')" % nav.get_hover_text())
	await _shot("hover_underline")
	var plain := _find(ce, "opacity")
	await _hover(ce, plain.x, plain.y + 2)
	_check(not nav.is_hover_active(), "Ctrl+hover over a property name underlines nothing")
	await _ctrl_click(ce, anim.x, anim.y + 2)
	_check(ce.has_selection() and ce.get_selected_text() == "pulse" and ce.get_selection_from_line() == 2, "Ctrl+click on pulse selects the @keyframes name on line 3")

	# C. Alt+F7 on a selector lists the usages in the panel; a click opens page.html.
	_caret_at(ce, ".card {", 2)
	await _key(KEY_F7, false, true)
	await _wait(0.6)
	var panel := _find_node("HtmlUsagesPanel")
	_check(panel != null, "Alt+F7 opens the usages panel")
	if panel != null:
		_check(panel.get_heading() == "Usages of .card", "panel heading is 'Usages of .card' (got '%s')" % panel.get_heading())
		_check(panel.get_place_count() == 9, "9 places for .card (got %d)" % panel.get_place_count())
		_check(panel.get_count_text().contains("4 files"), "grouped in 4 files (%s)" % panel.get_count_text())
		await _shot("usages_panel")
		# The row of the page.html usage.
		var tree: Tree = panel.get_tree_control()
		var item := tree.get_root().get_first_child()
		var target: TreeItem = null
		while item != null:
			if item.get_text(0).begins_with("res://page.html"):
				target = item.get_first_child()
			item = item.get_next()
		_check(target != null, "page.html has a group in the panel")
		if target != null:
			target.select(0)
			await _wait(0.8)
			_check(_path() == "res://page.html", "clicking a result opens page.html (at %s)" % _path())
			_check(_code().has_selection() and _code().get_selected_text() == "card", "... and selects the name")
	# page.html gets an unsaved change, to see the rename patch a buffer as one undo step.
	var page_ce := _code()
	page_ce.deselect()
	page_ce.set_caret_line(page_ce.get_line_count() - 1)
	page_ce.set_caret_column(page_ce.get_line(page_ce.get_line_count() - 1).length())
	page_ce.insert_text_at_caret("\n<!-- typed -->")
	await _wait(0.4)

	# D. Ctrl+B on class="card": several declarations, a chooser.
	_caret_at(page_ce, "card big", 2)
	var pnav := _nav(page_ce)
	await _key(KEY_B, true)
	_check(pnav.is_choosing() and pnav.get_chooser_count() == 4, "Ctrl+B on class=card offers the 4 declarations (got %d)" % pnav.get_chooser_count())
	await _shot("goto_chooser")
	var chooser: PopupMenu = pnav.get_chooser()
	var at := -1
	for i in chooser.item_count:
		if chooser.get_item_tooltip(i) == "res://style.css":
			at = i
			break
	pnav.choose(at)
	await _wait(0.8)
	_check(_path() == "res://style.css" and _code().get_selected_text() == "card", "choosing the style.css rule opens it with card selected")

	# E. Rename: a clash is refused, a name is previewed, a box can be unchecked, the files change.
	ce = _code()
	_caret_at(ce, ".card {", 2)
	await _key(KEY_F6, false, false, true)
	await _wait(0.6)
	var dialog: Object = _find_node("HtmlRenameDialog")
	_check(dialog != null and dialog.visible, "Shift+F6 opens the rename dialog")
	dialog.set_new_name("big")
	await _wait(0.3)
	_check(dialog.get_error().contains("already exists"), "renaming to an existing class is refused: %s" % dialog.get_error())
	await _shot("rename_clash")
	dialog.set_new_name("tile")
	await _wait(0.3)
	_check(dialog.get_error() == "" and dialog.get_site_count() == 9 and dialog.get_checked_count() == 9, "tile: 9 changes, all checked (%d/%d)" % [dialog.get_checked_count(), dialog.get_site_count()])
	await _shot("rename_preview")
	# Leave the scene alone.
	var tree2: Tree = dialog.get_tree_control()
	var f := tree2.get_root().get_first_child()
	while f != null:
		if f.get_text(1) == "res://scene.tscn":
			f.set_checked(0, false)
			var child := f.get_first_child()
			while child != null:
				child.set_checked(0, false)
				child = child.get_next()
		f = f.get_next()
	await _wait(0.3)
	dialog.confirm()
	await _wait(1.5)
	await _shot("rename_done")
	var css := FileAccess.get_file_as_string("res://style.css")
	_check(css.contains(".tile { color: var(--brand)") and css.contains(".tile:hover, .big") and css.contains("/* .card and --brand and pulse in a comment */"), "style.css renamed, its comment left alone")
	var gd := FileAccess.get_file_as_string("res://hud.gd")
	_check(gd.contains("add_class(\"tile\")") and gd.contains("query_selector(\".tile .big\")") and gd.contains("# view.query_selector(\".card\") in a comment") and gd.contains("print(\".card is just a string\")"), "hud.gd strings renamed, the comment and the other string left alone")
	var tscn := FileAccess.get_file_as_string("res://scene.tscn")
	_check(tscn.contains("source = \".card {"), "scene.tscn was unchecked: unchanged")
	var buffer := _editor_for("res://page.html")
	var page_text: String = (buffer.get_base_editor() as CodeEdit).get_text()
	_check(page_text.contains("class=\"tile big\"") and page_text.contains("class=\"card\" in a comment") and page_text.contains("<!-- typed -->"), "the open page.html buffer was patched, comment kept, typed text kept")
	# One undo reverts the rename in that buffer and nothing of what was typed.
	(buffer.get_base_editor() as CodeEdit).undo()
	page_text = (buffer.get_base_editor() as CodeEdit).get_text()
	_check(page_text.contains("class=\"card big\"") and page_text.contains("<!-- typed -->"), "one undo reverts the rename of the buffer, the typed comment stays")
