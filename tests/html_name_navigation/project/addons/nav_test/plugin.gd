@tool
extends EditorPlugin
## Drives the task 315 navigation (script names, menus, components, tag pairs, fonts) in a windowed editor (tests/html_name_navigation/run.sh).
## Prints "[NAME-TEST] ok|FAIL <what>" lines and "[NAME-TEST] DONE"; with NAME_OUT set it also writes screenshots there.

var out := OS.get_environment("NAME_OUT")
var failed := 0
var passed := 0


func _enter_tree() -> void:
	if OS.get_environment("NAME_TEST") != "":
		_run.call_deferred()


func _wait(seconds: float) -> void:
	await get_tree().create_timer(seconds).timeout


func _check(cond: bool, what: String) -> void:
	if cond:
		passed += 1
		print("[NAME-TEST] ok ", what)
	else:
		failed += 1
		print("[NAME-TEST] FAIL ", what)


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


func _menu_has(label: String, text: String, shot := "") -> bool:
	# The popup of a script editor menu button ("Go To", "Edit") after it was opened, so its about_to_popup ran.
	for mb in EditorInterface.get_script_editor().find_children("*", "MenuButton", true, false):
		if (mb as MenuButton).text == label:
			var popup := (mb as MenuButton).get_popup()
			(mb as MenuButton).show_popup()
			await _wait(0.4)
			if shot != "":
				await _shot(shot)
			var found := false
			for i in popup.item_count:
				if popup.get_item_text(i).contains(text):
					found = true
			popup.hide()
			return found
	return false


func _child_of_class(node: Node, cls: String) -> Node:
	for c in node.get_children(true):
		if c.get_class() == cls:
			return c
	return null


func _editor_text_or_file(path: String) -> String:
	for e in EditorInterface.get_script_editor().get_open_script_editors():
		var n := _nav(e.get_base_editor())
		if n != null and n.get_file_path() == path:
			return (e.get_base_editor() as CodeEdit).get_text()
	return FileAccess.get_file_as_string(path)


func _editor_for_text(needle: String) -> bool:
	for e in EditorInterface.get_script_editor().get_open_script_editors():
		var ce := e.get_base_editor() as CodeEdit
		if ce != null and ce.get_text().contains(needle):
			return true
	return false


func _run() -> void:
	await _wait(9.0)
	EditorInterface.set_main_screen_editor("Script")
	await _wait(1.5)
	await _scenario()
	print("[NAME-TEST] passed ", passed, " failed ", failed)
	print("[NAME-TEST] DONE")
	await _wait(1.0)
	get_tree().quit(1 if failed > 0 else 0)


func _open(path: String) -> void:
	if path.get_extension() == "gd":
		EditorInterface.edit_script(load(path))
	else:
		# A page or a style sheet: the row of the script editor's document list.
		for list in EditorInterface.get_script_editor().find_children("*", "ItemList", true, false):
			for i in (list as ItemList).item_count:
				if (list as ItemList).get_item_text(i).begins_with(path.get_file()):
					(list as ItemList).select(i)
					(list as ItemList).item_selected.emit(i)
	await _wait(1.0)


func _pick_dialog(new_name: String) -> Object:
	var dialog: Object = _find_node("HtmlRenameDialog")
	if dialog != null:
		dialog.set_new_name(new_name)
		await _wait(0.4)
	return dialog


func _scenario() -> void:
	# A. The script's text edit has the navigation, and its menus show the entries.
	await _open("res://screen.gd")
	var ce := _code()
	_check(_path() == "res://screen.gd", "screen.gd is the current editor (%s)" % _path())
	_check(_nav(ce) != null, "a .gd text edit has the name navigation")
	_check(ce.has_meta("find_usages"), "... and offers it to the menus")
	_check(await _menu_has("Go To", "Find Usages", "goto_menu"), "Go To lists Find Usages")
	_check(await _menu_has("Go To", "Go to Declaration"), "Go To lists Go to Declaration")
	_check(await _menu_has("Edit", "Rename (HTML and CSS)", "edit_menu"), "Edit lists Rename")

	# B. A string in a script: Alt+F7 finds the class's usages.
	_caret_at(ce, "\".panel\"", 3)
	await _key(KEY_F7, false, true)
	await _wait(0.6)
	var panel := _find_node("HtmlUsagesPanel")
	_check(panel != null and panel.get_heading() == "Usages of .panel", "Alt+F7 on \".panel\" in screen.gd lists the usages of .panel")
	await _shot("usages_from_gd")

	# C. A handler: Shift+F6 on the func renames it in the page and the script (the call too).
	_caret_at(ce, "func _on_pick", 7)
	await _key(KEY_F6, false, false, true)
	await _wait(0.6)
	var dialog: Object = await _pick_dialog("_on_choose")
	_check(dialog != null and dialog.visible, "Shift+F6 on a func a page names opens the rename dialog")
	_check(dialog.get_error() == "" and dialog.get_site_count() == 3, "_on_choose: 3 changes (func, call, page) (%d, '%s')" % [dialog.get_site_count(), dialog.get_error()])
	await _shot("rename_handler")
	dialog.confirm()
	await _wait(1.5)
	var gd := FileAccess.get_file_as_string("res://screen.gd")
	var page := FileAccess.get_file_as_string("res://screen.html")
	_check(gd.contains("func _on_choose(event):") and gd.contains("\t_on_choose(null)") and not gd.contains("_on_pick"), "screen.gd: the func and its call renamed")
	_check(page.contains("on:click=\"_on_choose(item)\""), "screen.html: the handler renamed")

	# D. A variable the page reads.
	ce = _code()
	_caret_at(ce, "var score", 5)
	await _key(KEY_F6, false, false, true)
	await _wait(0.6)
	dialog = await _pick_dialog("points")
	_check(dialog.get_error() == "" and dialog.get_site_count() == 3, "score -> points: 3 changes (%d, '%s')" % [dialog.get_site_count(), dialog.get_error()])
	dialog.confirm()
	await _wait(1.5)
	gd = FileAccess.get_file_as_string("res://screen.gd")
	_check(gd.contains("var points = 0") and gd.contains("\tpoints += 1") and gd.contains("print(\"score is a word\")"), "screen.gd: the variable renamed, the string left")
	_check(FileAccess.get_file_as_string("res://screen.html").contains("{{ points }}"), "screen.html: {{ points }}")

	# E. A component: the tag, the file.
	await _open("res://screen.html")
	ce = _code()
	_caret_at(ce, "<my-card", 3)
	await _key(KEY_F6, false, false, true)
	await _wait(0.6)
	dialog = await _pick_dialog("info-card")
	_check(dialog.get_error() == "", "info-card is accepted (%s)" % dialog.get_error())
	_check(dialog.get_summary().contains("moves to info-card.html"), "the summary says the file moves (%s)" % dialog.get_summary())
	await _shot("rename_component")
	dialog.confirm()
	await _wait(2.0)
	_check(FileAccess.file_exists("res://components/info-card.html") and not FileAccess.file_exists("res://components/my-card.html"), "components/my-card.html became info-card.html")
	_check(FileAccess.get_file_as_string("res://screen.html").contains("<info-card title=\"a\"></info-card>"), "screen.html: both tags renamed")
	_check(FileAccess.get_file_as_string("res://style.css").contains("info-card { color: red; }"), "style.css: the selector renamed")

	# F. A tag that is not a component: the pair.
	await _open("res://screen.html")
	ce = _code()
	_caret_at(ce, "<section>", 3)
	await _key(KEY_F6, false, false, true)
	await _wait(0.6)
	dialog = await _pick_dialog("article")
	_check(dialog.get_error() == "" and dialog.get_site_count() == 2, "section -> article: 2 changes (%d, '%s')" % [dialog.get_site_count(), dialog.get_error()])
	await _shot("rename_tag_pair")
	dialog.confirm()
	await _wait(1.5)
	_check(_code().get_text().contains("<article><span>x</span></article>"), "the open buffer has both tags renamed")

	# G. A font of two words.
	await _open("res://style.css")
	ce = _code()
	_caret_at(ce, "Open Sans", 3)
	await _key(KEY_F6, false, false, true)
	await _wait(0.6)
	dialog = await _pick_dialog("Noto Sans")
	_check(dialog.get_error() == "" and dialog.get_site_count() == 2, "Open Sans -> Noto Sans: 2 changes (%d, '%s')" % [dialog.get_site_count(), dialog.get_error()])
	await _shot("rename_font")
	dialog.confirm()
	await _wait(1.5)
	var css: String = _code().get_text()
	_check(css.contains("font-family: \"Noto Sans\";") and css.contains("font-family: 'Noto Sans', serif"), "the quoted use stayed quoted, the bare one got quotes")

	# I. Problems that reach other files (task 316): the gutter, a method created in the page's script, a rule in a linked sheet.
	await _open("res://screen.html")
	ce = _code()
	var cls := "fa" + "ncy" # Built, so this script does not name the class itself.
	var last := ce.get_line_count() - 1
	ce.deselect()
	ce.set_caret_line(last)
	ce.set_caret_column(ce.get_line(last).length())
	ce.insert_text_at_caret("\n<button class=\"" + cls + "\" on:click=\"_missing\">x</button><img src=\"nope.png\">")
	await _wait(2.5)
	var problems := _child_of_class(ce, "HtmlCodeProblems")
	_check(problems != null, "the page has the problems behaviour")
	var nope := _find(ce, "nope.png")
	_check(problems != null and problems.get_gutter_severity(nope.x) == 1, "the line of a missing file has a warning mark in the gutter (%d)" % [problems.get_gutter_severity(nope.x) if problems != null else -9])
	_check(problems != null and problems.get_gutter_severity(0) == -1, "a line with no problem has none")
	await _shot("problem_gutter")
	_caret_at(ce, "_missing", 3)
	await _wait(0.5)
	_check(problems.show_quick_fixes(), "Alt+Enter on an unknown handler offers fixes")
	await _wait(0.5)
	var fix_menu := _child_of_class(problems, "PopupMenu") as PopupMenu
	var create := -1
	if fix_menu != null:
		for i in fix_menu.item_count:
			if fix_menu.get_item_text(i).begins_with("Create method"):
				create = i
	_check(create >= 0, "one of them is Create method in screen.gd (%s)" % [fix_menu.get_item_text(create) if create >= 0 else "none"])
	await _shot("quick_fix_create_method")
	if create >= 0:
		fix_menu.id_pressed.emit(fix_menu.get_item_id(create))
		await _wait(1.5)
		var script_text := FileAccess.get_file_as_string("res://screen.gd")
		var open_gd := _editor_for_text("func _missing(event: HtmlEvent):")
		_check(script_text.contains("func _missing(event: HtmlEvent):") or open_gd, "screen.gd has the new method (file or open buffer)")
		await _shot("created_method")
	await _open("res://screen.html")
	ce = _code()
	_caret_at(ce, cls, 2)
	await _wait(0.5)
	problems = _child_of_class(ce, "HtmlCodeProblems")
	if problems.show_quick_fixes():
		await _wait(0.5)
		fix_menu = _child_of_class(problems, "PopupMenu") as PopupMenu
		var rule := -1
		for i in fix_menu.item_count:
			if fix_menu.get_item_text(i).begins_with("Create the rule '." + cls + "' in style.css"):
				rule = i
		_check(rule >= 0, "the class fix can create the rule in style.css")
		if rule >= 0:
			fix_menu.id_pressed.emit(fix_menu.get_item_id(rule))
			await _wait(1.5)
			var sheet := _editor_text_or_file("res://style.css")
			_check(sheet.contains("." + cls + " {"), "style.css has the new rule")
	else:
		_check(false, "the class fix menu opened")

	# H. A usage in a scene's inline source opens the inline source in the inspector.
	_caret_at(ce, ".panel {", 2)
	await _key(KEY_F7, false, true)
	await _wait(0.6)
	panel = _find_node("HtmlUsagesPanel")
	var index := -1
	if panel != null:
		var tree: Tree = panel.get_tree_control()
		var group := tree.get_root().get_first_child()
		var n := 0
		while group != null:
			var row := group.get_first_child()
			while row != null:
				if group.get_text(0).begins_with("res://inline.tscn"):
					index = n
				n += 1
				row = row.get_next()
			group = group.get_next()
	_check(index >= 0, "the usages of .panel include the inline source of inline.tscn")
	if index >= 0:
		panel.select_place(index)
		await _wait(2.0)
		var edited := EditorInterface.get_inspector().get_edited_object()
		_check(edited != null and edited.get_class() == "CssStyleSheet", "the inspector shows the CssStyleSheet sub-resource (%s)" % [edited.get_class() if edited != null else "nothing"])
		await _shot("inline_source")
