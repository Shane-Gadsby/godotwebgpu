@tool
extends EditorPlugin
# Drives the editor on the theme_stylesheet example: the Theme editor shows the items the style sheet decides as linked
# (read only, a way to the rule, a way to unlink them), "Go to Rule" opens the sheet at the line, an edit of the style sheet on
# disk reaches the theme and a running game, and unlinking makes an item an ordinary one.
# Prints "[THEME-TEST] <check> PASS|FAIL ..." per check and "[THEME-TEST] DONE <failures>", then quits. THEME_TEST_SHOTS names
# a folder for stills; THEME_TEST_PLAY=1 also runs the project and edits the sheet under the running game (the video).

var failures := 0
var shots := ""


func _enter_tree() -> void:
	if "--import" in OS.get_cmdline_args():
		return
	shots = OS.get_environment("THEME_TEST_SHOTS")
	_run.call_deferred()


func _frames(count := 3) -> void:
	for i in count:
		await get_tree().process_frame


func _seconds(s: float) -> void:
	await get_tree().create_timer(s).timeout


func _check(name: String, ok: bool, detail := "") -> void:
	print("[THEME-TEST] %s %s %s" % [name, "PASS" if ok else "FAIL", detail])
	if not ok:
		failures += 1


func _find_all(node: Node, cls: String, out: Array) -> Array:
	if node.get_class() == cls:
		out.push_back(node)
	for child in node.get_children(true):
		_find_all(child, cls, out)
	return out


func _shot(name: String) -> void:
	if shots.is_empty():
		return
	await _frames(5)
	EditorInterface.get_base_control().get_viewport().get_texture().get_image().save_png(shots.path_join(name + ".png"))


func _write_css(text: String) -> void:
	var f := FileAccess.open("res://style.css", FileAccess.WRITE)
	f.store_string(text)
	f.close()
	# The editor looks for changes when it gets the focus back: what switching from an outside editor does.
	get_tree().root.propagate_notification(Node.NOTIFICATION_APPLICATION_FOCUS_IN)


func _linked_count(theme: Theme, kind: int, type_name: String) -> int:
	var names: PackedStringArray
	match kind:
		Theme.DATA_TYPE_COLOR: names = theme.get_color_list(type_name)
		Theme.DATA_TYPE_STYLEBOX: names = theme.get_stylebox_list(type_name)
		_: names = PackedStringArray()
	var n := 0
	for item in names:
		if theme.is_theme_item_linked(kind, item, type_name):
			n += 1
	return n


var original_css := ""


func _run() -> void:
	await _seconds(2.0)
	original_css = FileAccess.get_file_as_string("res://style.css")
	if OS.get_environment("THEME_TEST_ONLY_PLAY") == "1":
		await _play()
		_done()
		return
	var theme: Theme = load("res://theme.tres")
	_check("the theme loads its style sheet", theme.stylesheet != null and theme.stylesheet.resource_path == "res://style.css")
	_check("Button/normal is linked", theme.is_theme_item_linked(Theme.DATA_TYPE_STYLEBOX, "normal", "Button"))
	_check("Button.danger is a linked variation", theme.is_type_variation_linked("danger"))
	var link := theme.get_theme_item_link(Theme.DATA_TYPE_COLOR, "font_color", "Button")
	_check("the link names the rule", link.get("selector", "") == "button" and int(link.get("line", 0)) > 0, str(link))
	var original_color := theme.get_color("font_color", "Button")
	EditorInterface.get_resource_filesystem().resources_reload.connect(func(r): print("[THEME-TEST] reload signal ", r))
	EditorInterface.get_resource_filesystem().filesystem_changed.connect(func(): print("[THEME-TEST] filesystem_changed"))

	EditorInterface.edit_resource(theme)
	await _frames(30)
	var type_editors := _find_all(EditorInterface.get_base_control(), "ThemeTypeEditor", [])
	_check("the Theme editor is open", not type_editors.is_empty())
	if type_editors.is_empty():
		_done()
		return
	var type_editor: Node = type_editors[0]

	# Select the Button type.
	var selected := false
	for list: ItemList in _find_all(type_editor, "ItemList", []):
		for i in list.item_count:
			if list.get_item_text(i) == "Button":
				list.select(i)
				list.item_selected.emit(i)
				selected = true
	_check("the Button type is selectable", selected)
	await _frames(20)
	if not shots.is_empty():
		# The bottom panel full height, for the still.
		var ev := InputEventKey.new()
		ev.keycode = KEY_F12
		ev.shift_pressed = true
		ev.pressed = true
		Input.parse_input_event(ev)
		await _frames(30)
	await _shot("theme_editor_linked")
	if not shots.is_empty():
		var ev2 := InputEventKey.new()
		ev2.keycode = KEY_F12
		ev2.shift_pressed = true
		ev2.pressed = true
		Input.parse_input_event(ev2)
		await _frames(20)

	var goto_buttons: Array[Button] = []
	var unlink_buttons: Array[Button] = []
	for button: Button in _find_all(type_editor, "Button", []):
		if button.tooltip_text.begins_with("Linked to the style sheet"):
			goto_buttons.push_back(button)
		elif button.tooltip_text.begins_with("Unlink Item"):
			unlink_buttons.push_back(button)
	var linked_colors := _linked_count(theme, Theme.DATA_TYPE_COLOR, "Button")
	var linked_boxes := _linked_count(theme, Theme.DATA_TYPE_STYLEBOX, "Button")
	_check("every linked item has a Go to Rule and an Unlink button", goto_buttons.size() == unlink_buttons.size() and goto_buttons.size() >= linked_colors + linked_boxes and linked_colors > 0, "%d rows, %d colours, %d boxes" % [goto_buttons.size(), linked_colors, linked_boxes])
	# The colour editor of every row that has a Go to Rule button is read only; a row of the default theme (no such button) is not asked.
	var linked_rows := 0
	var locked := 0
	for goto: Button in goto_buttons:
		var row := goto.get_parent().get_parent()
		for picker: ColorPickerButton in _find_all(row, "ColorPickerButton", []):
			linked_rows += 1
			if picker.disabled:
				locked += 1
	_check("their colour editors are read only", linked_rows > 0 and locked == linked_rows, "%d of %d" % [locked, linked_rows])
	var tooltip: String = goto_buttons[0].tooltip_text if not goto_buttons.is_empty() else ""
	_check("the tooltip says where the rule is", tooltip.contains("res://style.css:") and tooltip.contains("button"), tooltip.replace("\n", " | "))

	# Go to the rule.
	if not goto_buttons.is_empty() and OS.get_environment("THEME_TEST_SKIP_GOTO") != "1":
		goto_buttons[0].pressed.emit()
		await _frames(30)
		var script_editor := EditorInterface.get_script_editor()
		var current := script_editor.get_current_editor()
		var code: CodeEdit = current.get_base_editor() if current else null
		_check("Go to Rule opens the style sheet", code != null and code.text.contains("--accent"))
		if code:
			var line := code.get_caret_line() + 1
			var text := code.get_line(line - 1)
			_check("... at a line of the rule", text.contains("background") or text.contains("color") or text.contains("border") or text.contains("padding"), "line %d: %s" % [line, text])
		# Edit the sheet in the script editor and save it there.
		if code:
			var accent_before := theme.get_stylesheet_variable("--accent")
			code.text = code.text.replace("--accent: #4f8cff;", "--accent: #11aa55;")
			code.text_changed.emit()
			await _frames(5)
			_save_in_script_editor(code)
			await _seconds(1.5)
			_check("saving in the script editor reaches the theme", absf(theme.get_stylesheet_variable("--accent").g - 0.6667) < 0.001 and theme.get_stylesheet_variable("--accent") != accent_before, str(theme.get_stylesheet_variable("--accent")))
			await _seconds(1.2)
			_write_css(FileAccess.get_file_as_string("res://style.css").replace("--accent: #11aa55;", "--accent: #4f8cff;"))
			await _seconds(1.0)
		EditorInterface.set_main_screen_editor("2D")
		EditorInterface.edit_resource(theme)
		await _frames(20)

	# An edit of the style sheet on disk reaches the theme.
	var css := FileAccess.get_file_as_string("res://style.css")
	await _seconds(1.2)
	_write_css(css.replace("--accent: #4f8cff;", "--accent: #ff7a1a;").replace("color: var(--text);\n\tborder: 1px solid var(--border);\n\tborder-radius: var(--radius);", "color: #ffcc00;\n\tborder: 1px solid var(--border);\n\tborder-radius: var(--radius);"))
	var changed := false
	for i in 120:
		await _frames(2)
		if not theme.get_color("font_color", "Button").is_equal_approx(original_color):
			changed = true
			break
	_check("saving the style sheet changes the theme", changed, str(theme.get_color("font_color", "Button")))
	_check("... and its variables", is_equal_approx(theme.get_stylesheet_variable("--accent").r, 1.0), str(theme.get_stylesheet_variable("--accent")))
	await _frames(20)
	await _shot("theme_editor_after_edit")

	# Unlink takes an item over.
	if not unlink_buttons.is_empty():
		var before := _linked_count(theme, Theme.DATA_TYPE_COLOR, "Button") + _linked_count(theme, Theme.DATA_TYPE_STYLEBOX, "Button")
		# The rows were rebuilt by the edit: find the buttons again.
		var again: Array[Button] = []
		for button: Button in _find_all(type_editor, "Button", []):
			if button.tooltip_text.begins_with("Unlink Item"):
				again.push_back(button)
		again[0].pressed.emit()
		await _frames(30)
		var after := _linked_count(theme, Theme.DATA_TYPE_COLOR, "Button") + _linked_count(theme, Theme.DATA_TYPE_STYLEBOX, "Button")
		_check("Unlink makes one item an ordinary one", after == before - 1, "%d -> %d" % [before, after])
		_write_css(FileAccess.get_file_as_string("res://style.css").replace("--accent: #ff7a1a;", "--accent: #22cc88;"))
		await _seconds(2.0)
		_check("an unlinked item stays when the sheet changes again", _linked_count(theme, Theme.DATA_TYPE_COLOR, "Button") + _linked_count(theme, Theme.DATA_TYPE_STYLEBOX, "Button") == after)

	if OS.get_environment("THEME_TEST_PLAY") == "1":
		await _play()
	_done()


# The project runs from the editor and the sheet is edited under it, first in the script editor (typed and saved there), then
# from outside while the scene is open: the game prints "[GAME] theme changed ..." (main.gd) for each.
func _play() -> void:
	var settings := EditorInterface.get_editor_settings()
	settings.set_setting("run/window_placement/game_embed_mode", -1)
	settings.set_setting("run/window_placement/rect", 2)
	settings.set_setting("run/window_placement/rect_custom_position", Vector2(960, 0))
	_write_css(original_css)
	await _seconds(1.5)
	EditorInterface.open_scene_from_path("res://main.tscn")
	await _seconds(1.0)
	EditorInterface.play_main_scene()
	await _seconds(5.0)

	# The sheet in the script editor (the clip only: after the checks above the file was changed under the editor's buffer, and its
	# Save would ask what to do about it).
	if OS.get_environment("THEME_TEST_ONLY_PLAY") == "1":
		await _edit_in_script_editor()
	await _play_from_outside()


func _edit_in_script_editor() -> void:
	EditorInterface.edit_resource(load("res://style.css"))
	await _seconds(2.0)
	var current := EditorInterface.get_script_editor().get_current_editor()
	var code: CodeEdit = current.get_base_editor() if current else null
	if code:
		code.text = FileAccess.get_file_as_string("res://style.css") # the buffer may predate the file
		print("[THEME-TEST] EDIT 1 (script editor)")
		await _type_edit(code, "--accent: #4f8cff;", "--accent: #ff7a1a;")
		await _seconds(3.0)
		print("[THEME-TEST] EDIT 2 (script editor)")
		await _type_edit(code, "--radius: 8px;", "--radius: 20px;")
		await _type_edit(code, "--accent: #ff7a1a;", "--accent: #c04bff;")
		await _seconds(3.0)


# From outside, with the scene on screen.
func _play_from_outside() -> void:
	EditorInterface.set_main_screen_editor("2D")
	EditorInterface.open_scene_from_path("res://main.tscn")
	await _seconds(2.5)
	print("[THEME-TEST] EDIT 3 (from outside)")
	await _seconds(1.2)
	_write_css(_with_accent(FileAccess.get_file_as_string("res://style.css"), "#c04bff").replace("--surface-hi: #2a303c;", "--surface-hi: #3a2a50;").replace("--surface: #1e222b;", "--surface: #2a1e33;"))
	await _seconds(4.0)
	print("[THEME-TEST] EDIT 4 (from outside)")
	_write_css(_with_accent(FileAccess.get_file_as_string("res://style.css"), "#22cc88").replace("--radius: 20px;", "--radius: 2px;").replace("--radius: 8px;", "--radius: 2px;"))
	await _seconds(4.0)
	print("[THEME-TEST] STOP")
	EditorInterface.stop_playing_scene()
	await _seconds(1.0)


func _with_accent(css: String, color: String) -> String:
	var re := RegEx.create_from_string("--accent: #[0-9a-fA-F]{6};")
	return re.sub(css, "--accent: %s;" % color)


# Types the replacement in, a character at a time as far as the eye can see, then saves with Ctrl+S.
func _type_edit(code: CodeEdit, from: String, to: String) -> void:
	var line := -1
	for i in code.get_line_count():
		if code.get_line(i).contains(from):
			line = i
			break
	if line < 0:
		return
	code.set_caret_line(line)
	code.center_viewport_to_caret()
	await _seconds(0.8)
	code.set_line(line, code.get_line(line).replace(from, to))
	code.text_changed.emit()
	await _seconds(0.5)
	_save_in_script_editor(code)
	await _seconds(0.5)


# File > Save of the script editor, as a click on the menu does it.
func _save_in_script_editor(code: CodeEdit) -> void:
	var script_editor := EditorInterface.get_script_editor()
	for menu: MenuButton in _find_all(script_editor, "MenuButton", []):
		if menu.text != "File":
			continue
		var popup := menu.get_popup()
		for i in popup.item_count:
			if popup.get_item_text(i) == "Save":
				popup.id_pressed.emit(popup.get_item_id(i))
				return
	var ev := InputEventKey.new()
	ev.keycode = KEY_S
	ev.ctrl_pressed = true
	ev.pressed = true
	code.grab_focus()
	Input.parse_input_event(ev)


func _done() -> void:
	print("[THEME-TEST] DONE %d" % failures)
	get_tree().quit(failures)
