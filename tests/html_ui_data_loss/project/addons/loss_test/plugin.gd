@tool
extends EditorPlugin
# Task 618 (tests/html_ui_data_loss): undo with typing in the Source view, a write while another program changed the file, the unsaved marker with Save, and the
# clash dialog. Prints "[LP-TEST] <check> PASS|FAIL" and saves a screenshot per step into LP_SHOTS.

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
	if node.get_class() == cls:
		out.push_back(node)
	for child in node.get_children(true):
		_find_all(child, cls, out)
	# The Source and Styles docks of the UI screen are in the bottom panel (task 733); what is in them is still the screen's.
	if node.get_class() == "HtmlUIEditor":
		_find_all(node.get_source_dock(), cls, out)
		_find_all(node.get_styles_dock(), cls, out)
	return out

func _find(cls: String) -> Node:
	var found := _find_all(EditorInterface.get_base_control(), cls, [])
	return found[0] if not found.is_empty() else null

func _shot(label: String) -> void:
	var dir := OS.get_environment("LP_SHOTS")
	if dir.is_empty():
		return
	await _frames(4)
	shot_index += 1
	get_viewport().get_texture().get_image().save_png("%s/%02d_%s.png" % [dir, shot_index, label])

func _click_at(point: Vector2) -> void:
	var motion := InputEventMouseMotion.new()
	motion.position = point
	motion.global_position = point
	Input.parse_input_event(motion)
	await _frames(3)
	for pressed in [true, false]:
		var button := InputEventMouseButton.new()
		button.button_index = MOUSE_BUTTON_LEFT
		button.pressed = pressed
		button.position = point
		button.global_position = point
		if pressed:
			button.button_mask = MOUSE_BUTTON_MASK_LEFT
		Input.parse_input_event(button)
		await _frames(2)

func _element_point(selector: String) -> Vector2:
	var view: Control = _find("HtmlView")
	var element = view.query_selector(selector)
	if element == null:
		return Vector2(-1, -1)
	var rect: Rect2 = element.get_bounding_rect()
	return view.get_global_transform() * rect.get_center()

func _type(text: String) -> void:
	for ch in text:
		var key := InputEventKey.new()
		key.pressed = true
		key.unicode = ch.unicode_at(0)
		key.keycode = ch.unicode_at(0) as Key
		Input.parse_input_event(key)
		await _frames(1)

func _code_edit() -> CodeEdit:
	_show_source_dock()
	for e in _find_all(EditorInterface.get_base_control(), "CodeEdit", []):
		if e.is_visible_in_tree() and e.text.contains("Inventory"):
			return e
	return null

func _caret_to(code: CodeEdit, needle: String, add := 0) -> void:
	code.deselect()
	var lines := code.text.split("\n")
	for i in lines.size():
		var at := lines[i].find(needle)
		if at >= 0:
			code.set_caret_line(i, false)
			code.set_caret_column(at + add, false)
			return
	push_error("no line with " + needle)

func _disk() -> String:
	return FileAccess.get_file_as_string("res://page.html")

func _write_disk(text: String) -> void:
	var f := FileAccess.open("res://page.html", FileAccess.WRITE)
	f.store_string(text)
	f.close()

func _undo() -> void:
	var ur := EditorInterface.get_editor_undo_redo()
	var ed := _find("HtmlUIEditor")
	ur.get_history_undo_redo(ur.get_object_history_id(ed)).undo()

func _clash_dialog() -> ConfirmationDialog:
	for w in _find_all(EditorInterface.get_base_control(), "ConfirmationDialog", []):
		if w.title == "File changed outside the editor":
			return w
	return null

# The real key: the dialog's own X window is focused (no window manager runs here) and xdotool types Esc into it. A dialog embedded in
# the editor window gets the key pushed into it instead.
func _press_escape(dlg: Window) -> void:
	var out := []
	var found := OS.execute("xdotool", ["search", "--name", "File changed outside the editor"], out) == 0 and not String(out[0]).strip_edges().is_empty()
	if found:
		var win := String(out[0]).strip_edges().split("\n")[0]
		OS.execute("xdotool", ["windowfocus", "--sync", win], [])
		await _frames(3)
		OS.execute("xdotool", ["key", "Escape"], [])
		print("[LP-TEST] note: Esc sent to X window ", win)
		return
	var key_esc := InputEventKey.new()
	key_esc.pressed = true
	key_esc.keycode = KEY_ESCAPE
	key_esc.physical_keycode = KEY_ESCAPE
	dlg.push_input(key_esc)
	print("[LP-TEST] note: Esc pushed into the embedded dialog")

func _check_still_mine(label: String, ed: Node, code: CodeEdit, typed_here: String) -> void:
	_check("%s: the Source view keeps the typing" % label, code.text == typed_here and code.text.contains("MINE"), "")
	_check("%s: the file on disk is not written" % label, _disk().contains("THEIRS") and not _disk().contains("MINE"), "")
	_check("%s: still marked unsaved" % label, ed.has_unsaved_source())
	_check("%s: the question is still open" % label, ed.has_external_clash())

func _run() -> void:
	await _seconds(4.0)
	get_window().size = Vector2i(1600, 1000)
	EditorInterface.set_main_screen_editor("UI")
	EditorInterface.edit_resource(load("res://page.html"))
	await _seconds(2.0)
	var ed := _find("HtmlUIEditor")
	var original := _disk()
	var code := _code_edit()
	await _shot("00_opened")

	# 1. A Styles step, typing in the Source view, then Undo.
	await _seconds(1.0) # The bottom panel has opened for the Source, and the page has settled in what is left.
	await _click_at(_element_point("#footer"))
	ed.show_styles(true) # The Styles pane is a tab of the bottom panel (task 733): it builds its rows once it is on screen.
	await _seconds(0.5)
	_check("step: edit made", ed.test_style_edit("set_value", "element.style", "color", "red") or ed.test_style_edit("set_value", "#footer", "color", "red"))
	await _seconds(0.3)
	var after_step := _disk()
	_check("step: the file has the new colour", after_step.contains("color: red"), "")
	ed.show_source(true) # Back to the Source: one tab of the bottom panel at a time.
	await _seconds(0.5)
	code.grab_focus()
	_caret_to(code, '<h1 id="title">', 0)
	await _type("<!-- my note -->\n")
	await _frames(3)
	await _shot("01_typed_not_saved")
	_check("marker: the unsaved state is shown while typing waits", ed.has_unsaved_source())
	_undo()
	await _seconds(0.4)
	_check("undo: the typing is still in the Source view", code.text.contains("<!-- my note -->"), "")
	_check("undo: the step is undone", not code.text.contains("color: red"), "")
	await _seconds(1.5)
	_check("undo: the typing is in the file", _disk().contains("<!-- my note -->"), "")
	await _shot("02_after_undo")

	# 2. Another program writes the file; the next step keeps it.
	var outside := _disk().replace("</body>", "\t<p id=\"outside\">From another program</p>\n</body>")
	_write_disk(outside)
	await _click_at(_element_point("#footer"))
	await _seconds(0.3)
	ed.test_style_edit("set_value", "#footer", "color", "blue")
	await _seconds(0.5)
	var d := _disk()
	_check("outside: the other program's paragraph is still in the file", d.contains("From another program"), "")
	_check("outside: the step was made", d.contains("color: blue"), "")
	await _shot("03_outside_kept")

	# 3. Typing, then Save (Save all) at once: the file has it without waiting for the timer.
	code.grab_focus()
	_caret_to(code, '<h1 id="title">', 0)
	await _type("<!-- saved at once -->\n")
	await _frames(3)
	var before_save := _disk().contains("saved at once")
	var key := InputEventKey.new()
	key.pressed = true
	key.keycode = KEY_S
	key.physical_keycode = KEY_S
	key.ctrl_pressed = true
	Input.parse_input_event(key)
	await _frames(3)
	_check("save: typing is in the file at once (was %s before Save)" % before_save, _disk().contains("saved at once"), "")
	await _shot("04_after_save")

	# 4. The same lines typed here and written elsewhere: the editor asks.
	_caret_to(code, "<p id=\"footer\">", 15)
	code.select(code.get_caret_line(), code.get_caret_column(), code.get_caret_line(), code.get_caret_column() + 7)
	await _type("MINE")
	_write_disk(_disk().replace("2 items", "THEIRS items"))
	await _seconds(2.0)
	await _shot("05_clash")
	# The dialog is a window of its own: the whole screen is photographed too.
	var dir := OS.get_environment("LP_SHOTS")
	if not dir.is_empty():
		OS.execute("import", ["-window", "root", dir + "/05b_clash_root.png"])
	var dialog_up := false
	for w in _find_all(EditorInterface.get_base_control(), "ConfirmationDialog", []):
		if w.visible:
			dialog_up = true
	_check("clash: a dialog asks (new)", dialog_up and ed.has_external_clash())
	var typed_here := code.text

	# 5. Esc is "decide later" (task 676): the typing stays, nothing is written, the question stays open.
	_check("esc: the dialog is up before Esc", _clash_dialog() != null and _clash_dialog().visible)
	await _press_escape(_clash_dialog())
	await _frames(4)
	_check("esc: the dialog closed", _clash_dialog() != null and not _clash_dialog().visible)
	await _seconds(2.5) # Longer than the save timer: it must not write either.
	await _shot("06_after_esc")
	await _check_still_mine("esc", ed, code, typed_here)

	# 6. The close button is the same. The bar offers the question again.
	var again_ok := false
	if ed.has_method("ask_external_clash_again"):
		ed.ask_external_clash_again()
		await _frames(6)
		again_ok = _clash_dialog() != null and _clash_dialog().visible
	_check("close: the question can be asked again after Esc", again_ok)
	var dlg := _clash_dialog()
	if dlg:
		dlg.notification(Node.NOTIFICATION_WM_CLOSE_REQUEST) # What the window manager sends for the X button.
	await _frames(4)
	_check("close button: the dialog closed", _clash_dialog() != null and not _clash_dialog().visible)
	await _seconds(2.5)
	await _check_still_mine("close button", ed, code, typed_here)

	# 7. Show differences: both texts side by side.
	if ed.has_method("ask_external_clash_again"):
		ed.ask_external_clash_again()
		await _frames(6)
	dlg = _clash_dialog()
	var diff_button: Button = null
	if dlg:
		for b in _find_all(dlg, "Button", []):
			if b.text == "Show differences":
				diff_button = b
	_check("differences: the dialog has a Show differences button", diff_button != null)
	if diff_button:
		diff_button.pressed.emit()
		await _frames(8)
	var diff: Dictionary = ed.get_external_differences() if ed.has_method("get_external_differences") else {}
	_check("differences: the view is shown", diff.get("visible", false) and diff.get("dialog_visible", false))
	_check("differences: your side has your text", String(diff.get("mine", "")).contains("MINE") and not String(diff.get("mine", "")).contains("THEIRS"), "")
	_check("differences: the file's side has the file's text", String(diff.get("disk", "")).contains("THEIRS") and not String(diff.get("disk", "")).contains("MINE"), "")
	_check("differences: showing them wrote nothing", not _disk().contains("MINE") and code.text == typed_here)
	await _shot("07_differences")
	if not dir.is_empty():
		OS.execute("import", ["-window", "root", dir + "/07b_differences_root.png"])

	# 8. Keep my text (the dialog's own button) writes the typing over the file.
	dlg = _clash_dialog()
	if dlg:
		dlg.get_ok_button().pressed.emit()
	await _frames(6)
	_check("keep: the typing is in the file", _disk().contains("MINE") and not _disk().contains("THEIRS"), "")
	_check("keep: the question is closed", not ed.has_external_clash())
	print("[LP-TEST] DONE %d" % failures)
	get_tree().quit(1 if failures else 0)


# Source is a tab of the bottom panel (task 733): the tests that type in it show it first.
func _show_source_dock() -> void:
	var a: Array = _find_all(EditorInterface.get_base_control(), "HtmlUIEditor", [])
	if not a.is_empty():
		a[0].show_source(true)
