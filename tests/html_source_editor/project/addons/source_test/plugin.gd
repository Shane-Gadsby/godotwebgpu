@tool
extends EditorPlugin
# Task 404 (tests/html_source_editor): the HTML Source dock's code editor. Prints "[LP-TEST] <check> PASS|FAIL" and saves a
# screenshot per step into LP_SHOTS.

var failures := 0
var shot_index := 0

func _enter_tree() -> void:
	if "--import" in OS.get_cmdline_args():
		return
	_run.call_deferred()

func _frames(count := 3) -> void:
	for i in count:
		await get_tree().process_frame

func _seconds(s: float) -> void:
	await get_tree().create_timer(s).timeout

func _check(name: String, ok: bool, detail := "") -> void:
	print("[LP-TEST] %s %s %s" % [name, "PASS" if ok else "FAIL", detail])
	if not ok:
		failures += 1

func _find_all(node: Node, cls: String, out: Array) -> Array:
	if node.is_class(cls) or node.get_class() == cls:
		out.push_back(node)
	for child in node.get_children(true):
		_find_all(child, cls, out)
	return out

func _screen() -> Node:
	var found := _find_all(EditorInterface.get_base_control(), "HtmlUIEditor", [])
	return found[0] if not found.is_empty() else null

func _dock_all(cls: String) -> Array:
	return _find_all(_screen().get_source_dock(), cls, [])

func _visible(cls: String) -> Node:
	for n in _dock_all(cls):
		if n.is_visible_in_tree():
			return n
	return null

func _code() -> CodeEdit:
	_screen().show_source(true)
	return _visible("CodeEdit")

func _shot(label: String) -> void:
	var dir := OS.get_environment("LP_SHOTS")
	if dir.is_empty():
		return
	await _frames(4)
	shot_index += 1
	get_viewport().get_texture().get_image().save_png("%s/%02d_%s.png" % [dir, shot_index, label])

# The whole screen (ImageMagick): a popup menu is a window of its own.
func _shot_screen(label: String) -> void:
	var dir := OS.get_environment("LP_SHOTS")
	if dir.is_empty():
		return
	await _frames(4)
	shot_index += 1
	OS.execute("import", ["-window", "root", "%s/%02d_%s.png" % [dir, shot_index, label]])

# The bottom panel opens at its 220 px minimum: dragged up, so the code and its bars show.
func _taller_dock() -> void:
	var node: Node = _screen().get_source_dock()
	while node and not (node.get_parent() is SplitContainer and node.get_parent().vertical):
		node = node.get_parent()
	if node:
		var split: SplitContainer = node.get_parent()
		split.split_offset -= 200
	await _frames(5)

func _key(keycode: Key, ctrl := false, shift := false, alt := false) -> void:
	for pressed in [true, false]:
		var key := InputEventKey.new()
		key.pressed = pressed
		key.keycode = keycode
		key.physical_keycode = keycode
		key.ctrl_pressed = ctrl
		key.shift_pressed = shift
		key.alt_pressed = alt
		Input.parse_input_event(key)
		await _frames(2)
	await _frames(3)

func _caret_to(code: CodeEdit, needle: String, add := 0) -> void:
	code.deselect()
	for i in code.get_line_count():
		var at := code.get_line(i).find(needle)
		if at >= 0:
			code.set_caret_line(i, false)
			code.set_caret_column(at + add, false)
			return
	push_error("no line with " + needle)

# A menu of the dock's header ("Edit", "Search", "Go To") and the entry of that text, in it or in one of its submenus.
func _menu_entry(menu: String, entry: String) -> Array:
	for b in _dock_all("MenuButton"):
		if b.text == menu and b.is_visible_in_tree():
			b.about_to_popup.emit()
			return _entry_in(b.get_popup(), entry)
	return []

func _entry_in(popup: PopupMenu, entry: String) -> Array:
	for i in popup.item_count:
		if popup.get_item_text(i) == entry:
			return [popup, popup.get_item_id(i)]
		var sub := popup.get_item_submenu_node(i)
		if sub:
			var found := _entry_in(sub, entry)
			if not found.is_empty():
				return found
	return []

func _run_entry(menu: String, entry: String) -> bool:
	var found := _menu_entry(menu, entry)
	if found.is_empty():
		return false
	found[0].id_pressed.emit(found[1])
	await _frames(5)
	return true

func _find_bar() -> Control:
	var bar: Control = _visible("FindReplaceBar")
	return bar

func _run() -> void:
	await _seconds(4.0)
	get_window().size = Vector2i(1600, 1000)
	EditorInterface.set_main_screen_editor("UI")
	EditorInterface.edit_resource(load("res://page.html"))
	await _seconds(2.0)
	var ed := _screen()
	var code := _code()
	await _seconds(1.0)
	await _taller_dock()
	_check("opened: the source is shown", code != null and code.text.contains("Inventory"))
	await _shot("00_opened")

	# 1. Keys: Duplicate Selection, once.
	code.grab_focus()
	_caret_to(code, "2 items")
	code.select(code.get_caret_line(), code.get_caret_column(), code.get_caret_line(), code.get_caret_column() + 7)
	await _key(KEY_D, true, true)
	_check("Ctrl+Shift+D: the selection is duplicated once", code.text.contains("2 items2 items") and not code.text.contains("2 items2 items2 items"))
	await _seconds(1.5)
	_check("Ctrl+Shift+D: the edit reaches the file", FileAccess.get_file_as_string("res://page.html").contains("2 items2 items"))
	await _key(KEY_Z, true)
	_check("Ctrl+Z: one step takes it back", code.text.contains("2 items") and not code.text.contains("2 items2 items"))

	# 2. Toggle Comment by its key: once, not twice.
	code.grab_focus()
	_caret_to(code, "<h1")
	await _key(KEY_K, true)
	_check("Ctrl+K: the line is commented once", code.get_line(code.get_caret_line()).strip_edges().begins_with("<!--"), code.get_line(code.get_caret_line()))
	await _key(KEY_K, true)
	_check("Ctrl+K: and back", code.get_line(code.get_caret_line()).strip_edges().begins_with("<h1"))

	# 3. Find and replace.
	code.grab_focus()
	code.deselect()
	await _key(KEY_F, true)
	var bar := _find_bar()
	_check("Ctrl+F: the find bar is shown", bar != null)
	if bar:
		var field: LineEdit = _find_all(bar, "LineEdit", [])[0]
		field.text = "Shield"
		field.text_changed.emit("Shield")
		await _frames(5)
		field.text_submitted.emit("Shield")
		await _frames(5)
		_check("find: the word is selected in the code", code.get_selected_text() == "Shield", code.get_selected_text())
		await _shot("01_find")
		field.grab_focus()
		await _key(KEY_ESCAPE)
		_check("Esc: the find bar is closed", _find_bar() == null)

	# 4. Go to Line.
	code.grab_focus()
	await _key(KEY_G, true)
	var popup: Window = null
	for w in _find_all(EditorInterface.get_base_control(), "GotoLinePopup", []):
		if w.visible:
			popup = w
	_check("Ctrl+G: Go to Line is asked", popup != null)
	if popup:
		popup.hide()
		await _frames(3)

	# 5. A menu entry.
	code = _code()
	code.grab_focus()
	_caret_to(code, "<p id=\"footer\">")
	var lines := code.get_line_count()
	var ran: bool = await _run_entry("Edit", "Duplicate Lines")
	_check("menu: Edit has Duplicate Lines and it duplicates the line", ran and code.get_line_count() == lines + 1)
	if ran:
		await _run_entry("Edit", "Undo")
	_check("menu: the other menus are there", not _menu_entry("Search", "Find...").is_empty() and not _menu_entry("Go To", "Go to Line...").is_empty())
	_caret_to(code, "class=\"card\"", 7)
	_check("menu: the HTML name commands are in them", not _menu_entry("Edit", "Rename (HTML and CSS)").is_empty() and not _menu_entry("Go To", "Find Usages (HTML and CSS)").is_empty())
	var edit_menu: PopupMenu = _menu_entry("Edit", "Reformat Code")[0] if not _menu_entry("Edit", "Reformat Code").is_empty() else null
	_check("menu: Reformat Code is offered", edit_menu != null)
	if edit_menu:
		for b in _dock_all("MenuButton"):
			if b.text == "Edit" and b.is_visible_in_tree():
				b.show_popup()
		await _frames(8)
		for b in _dock_all("MenuButton"):
			if b.text == "Edit" and b.is_visible_in_tree():
				# Near the foot of the window it opens upwards, so it is not a short strip to scroll.
				_check("menu: the Edit menu is shown whole", edit_menu.size.y >= edit_menu.get_contents_minimum_size().y - 4, "%s of %s at %s, button %s" % [edit_menu.size.y, edit_menu.get_contents_minimum_size().y, edit_menu.position, b.get_screen_position()])
		await _shot_screen("02_edit_menu")
		edit_menu.hide()
		await _frames(3)

	# 6. Keys pressed elsewhere do not reach the code.
	var before := code.text
	var tree: Tree = _find_all(ed, "Tree", [])[0] if not _find_all(ed, "Tree", []).is_empty() else null
	var other: Control = _find_all(EditorInterface.get_base_control(), "HtmlView", [])[0]
	other.focus_mode = Control.FOCUS_ALL
	other.grab_focus()
	await _frames(3)
	code.select(0, 0, 0, 5)
	await _key(KEY_D, true, true)
	await _key(KEY_DOWN, true, false, true)
	_check("keys elsewhere: the code is untouched", code.text == before)
	code.deselect()

	# 7. One status bar, and the caret is in it.
	code.grab_focus()
	_caret_to(code, "Inventory")
	await _frames(5)
	var place := ""
	for b in _dock_all("Button"):
		if b.is_visible_in_tree() and b.text.contains(" : "):
			place = b.text
	_check("status: line and column in the code editor's bar", place.strip_edges().begins_with(str(code.get_caret_line() + 1)), place)

	# 8. The text editor settings are followed live.
	var settings := EditorInterface.get_editor_settings()
	var wrap_before: int = settings.get_setting("text_editor/appearance/lines/word_wrap")
	settings.set_setting("text_editor/appearance/lines/word_wrap", 1)
	await _frames(5)
	_check("settings: word wrap on", code.wrap_mode == TextEdit.LINE_WRAPPING_BOUNDARY)
	settings.set_setting("text_editor/appearance/lines/word_wrap", 0)
	await _frames(5)
	_check("settings: word wrap off", code.wrap_mode == TextEdit.LINE_WRAPPING_NONE)
	settings.set_setting("text_editor/appearance/lines/word_wrap", wrap_before)
	await _seconds(1.5)
	_check("saved: nothing is left unsaved once typing stops", not ed.has_unsaved_source())
	await _shot("03_before_switch")

	# 9. Another file of the page: its own undo history.
	var page_text := code.text
	var files: OptionButton = null
	for o in _dock_all("OptionButton"):
		if o.is_visible_in_tree() and o.item_count > 1:
			files = o
	_check("files: the page's style sheet is offered", files != null)
	if files:
		files.select(1)
		files.item_selected.emit(1)
		await _seconds(1.0)
		code = _code()
		_check("css: its text is shown", code.text.contains("font-family"))
		var css := code.text
		code.grab_focus()
		await _key(KEY_Z, true)
		await _seconds(1.5)
		_check("css: Ctrl+Z does not bring the page's text into the style sheet", code.text == css and FileAccess.get_file_as_string("res://style.css") == css, code.text.left(40))
		files.select(0)
		files.item_selected.emit(0)
		await _seconds(1.0)
		code = _code()
		_check("page: back, with its text", code.text == page_text)

	# 10. The script editor's tab of the same file holds the one unsaved copy.
	EditorInterface.set_main_screen_editor("Script")
	await _seconds(1.0)
	var tab := EditorInterface.get_script_editor().get_current_editor()
	var theirs: CodeEdit = tab.get_base_editor() as CodeEdit if tab else null
	_check("script tab: page.html is open there", theirs != null and theirs.text.contains("Inventory"))
	if theirs:
		theirs.grab_focus()
		_caret_to(theirs, "<p id=\"footer\">")
		theirs.insert_text_at_caret("<!-- typed in the script editor -->")
		await _frames(5)
		EditorInterface.set_main_screen_editor("UI")
		await _seconds(0.5)
		code = _code()
		code.grab_focus()
		await _seconds(0.5)
		_check("script tab: its unsaved typing is in the Source view", code.text.contains("typed in the script editor"))
		_caret_to(code, "<h1 id=\"title\">")
		code.insert_text_at_caret("<!-- typed in the dock -->")
		await _seconds(1.5)
		_check("script tab: typing in the Source view lands in that one buffer", theirs.text.contains("typed in the dock") and theirs.text.contains("typed in the script editor"))
		_check("script tab: and the file is not written behind it", not FileAccess.get_file_as_string("res://page.html").contains("typed in"))
	print("[LP-TEST] DONE %d" % failures)
	get_tree().quit(1 if failures else 0)
