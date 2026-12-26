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
#   {"cmd": "history"}                    the UI screen's undo history: {version, undo, redo}
#   {"cmd": "metadata"}                   the project's editor metadata file (where the screens save what the user set), as text
#   {"cmd": "user_size", "w": 900, "h": 600}   the user sets the toolbar's size boxes
#   {"cmd": "open_page", "page": "other.html"}  another file is opened on the screen
#   {"cmd": "layout_tick", "node": 3, "on": true}  the user ticks a container's box in the Layout pane
#   {"cmd": "click_at", "x": 100, "y": 50}  a real mouse click at a point of the editor window
#   {"cmd": "layout_state"}               the layout overlays (get_layout_state)
#   {"cmd": "setting", "enable": true, "port": 9333}     the editor settings
#   {"cmd": "console_fire", "selector": "#buy", "kind": "script_error", "type": "click"}  adds a listener that fails ("script_error": a
#                                           script error, "freed": its object was freed) to the element and clicks it; "again" only clicks
#   {"cmd": "add_listener", "selector": "#buy", "type": "click", "capture": false}  adds a listener of the plugin's own to the element
#   {"cmd": "debug_draw"}                 the preview's debug drawing mode (HtmlView.DebugDraw) and its update statistics
#   {"cmd": "play_scene", "path": "res://empty.tscn"}  another scene is run (the editor's debugger server listens while it does: device_test.mjs)
#   {"cmd": "play"} / {"cmd": "stop"}     the game (game.tscn) is run, in a window of its own, and the stop button
#   {"cmd": "godot_breakpoint", "path": "res://hero.gd", "line": 12, "on": true}   a click in the gutter of Godot's own script editor (1-based line)
#   {"cmd": "godot_gutter", "path": "res://hero.gd"}   the lines (1-based) the gutter of Godot's script editor shows as breakpoints for that script
#   {"cmd": "show_script", "path": "res://hero.gd", "line": 12}   the script editor opens on that script (it stays on that screen, for a screenshot)
#   {"cmd": "godot_breakpoints"}          what the Breakpoints list of each debugger tab holds: {"trees": [{path: [lines]}, ...]}
#   {"cmd": "quit"}

var dir := OS.get_environment("CDP_TEST_DIR")
var port := int(OS.get_environment("CDP_TEST_PORT"))
# The page the screen opens: CDP_TEST_PAGE (a file of the project), page.html by default.
var page := OS.get_environment("CDP_TEST_PAGE") if not OS.get_environment("CDP_TEST_PAGE").is_empty() else "page.html"
var seq_done := -1
var _kept: Array = []


# A listener that fails, for the console test: it is the editor plugin's own script, so the failure is a real script error in a handler.
class Boom extends RefCounted:
	func boom(_e):
		var n = null
		n.explode()


func _enter_tree() -> void:
	if "--import" in OS.get_cmdline_args() or dir.is_empty():
		return
	_run.call_deferred()


func _frames(count := 3) -> void:
	for i in count:
		await get_tree().process_frame


# The code editor of Godot's script editor that shows a script, opened at a line.
func _script_editor_for(script: Script, line: int) -> CodeEdit:
	EditorInterface.edit_script(script, line)
	EditorInterface.set_main_screen_editor("Script")
	await _frames(6)
	for e in _find_all(EditorInterface.get_base_control(), "CodeEdit", []):
		if e.is_visible_in_tree() and e.text.begins_with(script.source_code.substr(0, 40)):
			return e
	return null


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
	_show_source_dock()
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
	# Two editors on one machine share the debugger's port (6007), and a game then joins the wrong editor: every part has a port of its own.
	settings.set_setting("network/debug/remote_port", port + 7)
	settings.set_setting("network/html_ui_devtools/port", port)
	settings.set_setting("network/html_ui_devtools/enable", true)
	# The device link of release exports (link_test): the one part that asks for it.
	var link_port := OS.get_environment("CDP_TEST_LINK_PORT")
	if not link_port.is_empty():
		settings.set_setting("network/html_ui_devtools/device_link_port", int(link_port))
		settings.set_setting("network/html_ui_devtools/device_link_enable", true)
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
		"play":
			EditorInterface.get_editor_settings().set_setting("run/window_placement/game_embed_mode", -1)
			EditorInterface.play_custom_scene("res://game.tscn")
			return {}
		"play_scene":
			EditorInterface.get_editor_settings().set_setting("run/window_placement/game_embed_mode", -1)
			EditorInterface.play_custom_scene(str(cmd.path))
			return {}
		"stop":
			EditorInterface.stop_playing_scene()
			return {}
		"godot_breakpoint":
			var edit := await _script_editor_for(load(cmd.path) as Script, int(cmd.line))
			if edit == null:
				return {"error": "no code editor shows " + str(cmd.path)}
			edit.set_line_as_breakpoint(int(cmd.line) - 1, bool(cmd.on))
			await _frames(3)
			EditorInterface.set_main_screen_editor("UI")
			return {}
		"godot_gutter":
			var edit := await _script_editor_for(load(cmd.path) as Script, 1)
			if edit == null:
				return {"error": "no code editor shows " + str(cmd.path)}
			var rows := []
			for row in edit.get_breakpointed_lines():
				rows.push_back(row + 1)
			EditorInterface.set_main_screen_editor("UI")
			return {"lines": rows}
		"show_script":
			# Godot's script editor shows a script (a look at its gutter), and stays on that screen.
			var edit := await _script_editor_for(load(cmd.path) as Script, int(cmd.get("line", 1)))
			return {} if edit != null else {"error": "no code editor shows " + str(cmd.path)}
		"godot_breakpoints":
			var trees := []
			for t in _find_all(EditorInterface.get_base_control(), "Tree", []):
				if t.get_root() == null or t.get_column_title(0) != "Breakpoints":
					continue
				var files := {}
				for file in t.get_root().get_children():
					var lines := []
					for item in file.get_children():
						lines.push_back(int(item.get_meta("line")))
					files[file.get_text(0)] = lines
				trees.push_back(files)
			return {"trees": trees}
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
		"history":
			var manager := EditorInterface.get_editor_undo_redo()
			var h := manager.get_history_undo_redo(manager.get_object_history_id(screen))
			return {"version": h.get_version(), "undo": h.has_undo(), "redo": h.has_redo()}
		"metadata":
			var meta_path := ProjectSettings.globalize_path("res://.godot/editor/project_metadata.cfg")
			return {"text": FileAccess.get_file_as_string(meta_path) if FileAccess.file_exists(meta_path) else ""}
		"user_size":
			var spins := _find_all(screen, "SpinBox", [])
			spins[0].value = cmd["w"]
			spins[1].value = cmd["h"]
			await _frames(3)
			return {"state": screen.get_preview_state()}
		"open_page":
			EditorInterface.edit_resource(load("res://" + cmd["page"]))
			await get_tree().create_timer(1.5).timeout
			return {"state": screen.get_preview_state()}
		"layout_tick":
			var ticked: bool = screen.test_layout_toggle(cmd["node"], cmd["on"])
			await _frames(3)
			return {"done": ticked, "layout": screen.get_layout_state()}
		"click_at":
			await _click_at(Vector2(cmd["x"], cmd["y"]))
			await get_tree().create_timer(0.3).timeout
			return {"state": screen.get_preview_state()}
		"debug_draw":
			var dd_view: Node = _find("HtmlView")
			return {"draw": dd_view.get_debug_draw(), "stats": dd_view.get_update_stats()}
		"layout_state":
			screen.test_refresh_layout()
			return {"layout": screen.get_layout_state()}
		"console_fire":
			var view: Node = _find("HtmlView")
			var el = view.query_selector(cmd["selector"])
			if el == null:
				return {"error": "no such element"}
			var kind: String = cmd.get("kind", "script_error")
			var type: String = cmd.get("type", "click")
			if kind == "script_error":
				var b := Boom.new()
				_kept.push_back(b)
				el.add_event_listener(type, Callable(b, "boom"))
			elif kind == "freed":
				var o := Object.new()
				el.add_event_listener(type, Callable(o, "free"))
				o.free()
			if type == "click":
				el.click()
			await _frames(2)
			return {"ok": true}
		"add_listener":
			var view: Node = _find("HtmlView")
			var el = view.query_selector(cmd["selector"])
			if el == null:
				return {"error": "no such element"}
			var q: RefCounted = load("res://addons/cdp_test/quiet_listener.gd").new()
			_kept.push_back(q)
			el.add_event_listener(cmd.get("type", "click"), Callable(q, "quiet"), bool(cmd.get("capture", false)))
			return {"ok": true}
		"set_settings":
			var all_settings := EditorInterface.get_editor_settings()
			for key in cmd["settings"]:
				all_settings.set_setting(key, cmd["settings"][key])
			await _frames(5)
			return {"ok": true}
		"setting":
			var settings := EditorInterface.get_editor_settings()
			if cmd.has("port"):
				settings.set_setting("network/html_ui_devtools/port", int(cmd["port"]))
			settings.set_setting("network/html_ui_devtools/enable", bool(cmd["enable"]))
			await _frames(5)
			return {"state": screen.get_preview_state()}
	return {"error": "unknown command"}


# Source is a tab of the bottom panel (task 733): the tests that type in it show it first.
func _show_source_dock() -> void:
	var a: Array = _find_all(EditorInterface.get_base_control(), "HtmlUIEditor", [])
	if not a.is_empty():
		a[0].show_source(true)
