@tool
extends EditorPlugin
# The editor's half of tests/cdp_devtools: opens the page on the UI main screen, turns the DevTools listener on (the editor setting),
# writes ready.json, then does what cmd.json asks (written by cdp_test.mjs) and answers in out.json. Commands, one at a time:
#   {"cmd": "state"}                       the screen's preview state (get_preview_state)
#   {"cmd": "click", "selector": "#sword"}  a real mouse click on the element in the preview
#   {"cmd": "hover", "selector": "#sword"}  the pointer moves over the element
#   {"cmd": "key", "key": "escape"}         a key press
#   {"cmd": "source_replace", "from": "..", "to": ".."}  the Source view's text changes, as typing does
#   {"cmd": "file_text", "from": "..", "to": ".."}       the page's text is set as undo and the designer do (set_file_text)
#   {"cmd": "set_file", "path": "res://style.css", "text": ".."}  any file's text is set as undo does (set_file_text)
#   {"cmd": "style_edit", "op": "set_value", "selector": "h1", "property": "color", "value": "red"}  an edit in the editor's own Styles pane
#   {"cmd": "screenshot", "path": "/tmp/x.png"}  the editor window as a PNG
#   {"cmd": "undo"} / {"cmd": "redo"}      the editor's undo and redo of the UI screen's history
#   {"cmd": "clear_history"}              the editor's undo history of the UI screen is emptied
#   {"cmd": "setting", "enable": true, "port": 9333}     the editor settings
#   {"cmd": "quit"}

var dir := OS.get_environment("CDP_TEST_DIR")
var port := int(OS.get_environment("CDP_TEST_PORT"))
# The page the screen opens: CDP_TEST_PAGE (a file of the project), page.html by default.
var page := OS.get_environment("CDP_TEST_PAGE") if not OS.get_environment("CDP_TEST_PAGE").is_empty() else "page.html"
var seq_done := -1


func _enter_tree() -> void:
	if "--import" in OS.get_cmdline_args() or dir.is_empty():
		return
	_run.call_deferred()


func _frames(count := 3) -> void:
	for i in count:
		await get_tree().process_frame


func _find_all(node: Node, cls: String, out: Array) -> Array:
	if node.get_class() == cls:
		out.push_back(node)
	for child in node.get_children(true):
		_find_all(child, cls, out)
	return out


func _find(cls: String) -> Node:
	var found := _find_all(EditorInterface.get_base_control(), cls, [])
	return found[0] if not found.is_empty() else null


func _screen() -> Node:
	return _find("HtmlUIEditor")


func _write(name: String, data: Variant) -> void:
	var f := FileAccess.open(dir.path_join(name + ".tmp"), FileAccess.WRITE)
	f.store_string(JSON.stringify(data))
	f.close()
	DirAccess.rename_absolute(dir.path_join(name + ".tmp"), dir.path_join(name))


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
	return view.get_global_transform() * (rect.position + Vector2(6, rect.size.y / 2.0))


func _code_edit() -> CodeEdit:
	for e in _find_all(EditorInterface.get_base_control(), "CodeEdit", []):
		if e.is_visible_in_tree() and e.text.contains("Inventory"):
			return e
	return null


func _run() -> void:
	await get_tree().create_timer(4.0).timeout
	get_window().size = Vector2i(1600, 1000)
	EditorInterface.set_main_screen_editor("UI")
	EditorInterface.edit_resource(load("res://" + page))
	await get_tree().create_timer(2.0).timeout
	var settings := EditorInterface.get_editor_settings()
	# What the listener is before anyone turned it on: the setting's default and whether anything listens.
	var before := {"default_enable": settings.get_setting("network/html_ui_devtools/enable"), "default_port": settings.get_setting("network/html_ui_devtools/port"), "listening": _screen().get_preview_state().devtools.listening}
	settings.set_setting("network/html_ui_devtools/port", port)
	settings.set_setting("network/html_ui_devtools/enable", true)
	await _frames(5)
	_write("ready.json", {"port": port, "before": before, "state": _screen().get_preview_state()})
	while true:
		await get_tree().create_timer(0.05).timeout
		var path := dir.path_join("cmd.json")
		if not FileAccess.file_exists(path):
			continue
		var cmd = JSON.parse_string(FileAccess.get_file_as_string(path))
		DirAccess.remove_absolute(path)
		if typeof(cmd) != TYPE_DICTIONARY:
			continue
		var result := await _do(cmd)
		if cmd.get("cmd") == "quit":
			_write("out.json", {"seq": cmd.get("seq", 0)})
			get_tree().quit(0)
			return
		result["seq"] = cmd.get("seq", 0)
		_write("out.json", result)


func _do(cmd: Dictionary) -> Dictionary:
	var screen := _screen()
	match cmd.get("cmd", ""):
		"state":
			return {"state": screen.get_preview_state()}
		"click":
			await _click_at(_element_point(cmd.selector))
			await get_tree().create_timer(0.3).timeout
			return {"state": screen.get_preview_state()}
		"hover":
			var point := _element_point(cmd.selector)
			var motion := InputEventMouseMotion.new()
			motion.position = point
			motion.global_position = point
			Input.parse_input_event(motion)
			await _frames(4)
			return {"state": screen.get_preview_state()}
		"key":
			var key := InputEventKey.new()
			key.pressed = true
			key.keycode = KEY_ESCAPE
			Input.parse_input_event(key)
			await _frames(3)
			return {"state": screen.get_preview_state()}
		"source_replace":
			var code := _code_edit()
			code.text = code.text.replace(cmd["from"], cmd["to"])
			code.text_changed.emit()
			await get_tree().create_timer(1.0).timeout
			await _frames(3)
			return {"state": screen.get_preview_state()}
		"file_text":
			var text := FileAccess.get_file_as_string("res://" + page)
			screen.set_file_text("res://" + page, text.replace(cmd["from"], cmd["to"]))
			await get_tree().create_timer(0.5).timeout
			return {"state": screen.get_preview_state()}
		"set_file":
			screen.set_file_text(cmd["path"], cmd["text"])
			await get_tree().create_timer(0.5).timeout
			return {"state": screen.get_preview_state()}
		"style_edit":
			var done: bool = screen.test_style_edit(cmd["op"], cmd["selector"], cmd["property"], cmd.get("value", ""))
			await get_tree().create_timer(0.5).timeout
			return {"done": done, "state": screen.get_preview_state(), "rows": screen.test_describe_styles()}
		"styles":
			return {"rows": screen.test_describe_styles()}
		"screenshot":
			await _frames(2)
			EditorInterface.get_base_control().get_viewport().get_texture().get_image().save_png(cmd["path"])
			return {"saved": cmd["path"]}
		"undo", "redo":
			var ur := EditorInterface.get_editor_undo_redo()
			var history := ur.get_history_undo_redo(ur.get_object_history_id(screen))
			var did: bool = history.undo() if cmd["cmd"] == "undo" else history.redo()
			await get_tree().create_timer(0.5).timeout
			return {"done": did, "state": screen.get_preview_state(), "rows": screen.test_describe_styles()}
		"clear_history":
			var manager := EditorInterface.get_editor_undo_redo()
			manager.clear_history(manager.get_object_history_id(screen), true)
			return {"done": true}
		"setting":
			var settings := EditorInterface.get_editor_settings()
			if cmd.has("port"):
				settings.set_setting("network/html_ui_devtools/port", int(cmd["port"]))
			settings.set_setting("network/html_ui_devtools/enable", bool(cmd["enable"]))
			await _frames(5)
			return {"state": screen.get_preview_state()}
	return {"error": "unknown command"}
