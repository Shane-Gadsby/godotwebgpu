@tool
extends EditorPlugin

# What the Node dock's Connect dialog does when it creates a callback: EditorNode's script_add_function_request.

var fails := 0

func _check(cond: bool, what: String) -> void:
	print(("GDBSIG PASS " if cond else "GDBSIG FAIL ") + what)
	if not cond:
		fails += 1

func _editor_node() -> Node:
	for c in get_tree().root.get_children(true):
		if c.has_signal("script_add_function_request"):
			return c
	return null

func _add_callbacks(path: String) -> String:
	var scr: Script = load(path)
	var node := Node.new()
	node.set_script(scr)
	EditorInterface.edit_script(scr)
	await get_tree().create_timer(0.5).timeout
	var en := _editor_node()
	en.emit_signal("script_add_function_request", node, "_on_button_pressed", PackedStringArray(["index: int"]))
	await get_tree().create_timer(0.3).timeout
	en.emit_signal("script_add_function_request", node, "_on_timeout", PackedStringArray())
	await get_tree().create_timer(0.3).timeout
	node.free()
	return FileAccess.get_file_as_string(path)

func _parses(path: String) -> bool:
	var scr: GDScript = ResourceLoader.load(path, "", ResourceLoader.CACHE_MODE_IGNORE)
	return scr != null and scr.reload() == OK

func _ready() -> void:
	await get_tree().create_timer(2.0).timeout
	_check(_editor_node() != null, "found the editor node")

	var braced := await _add_callbacks("res://player.gdb")
	print(braced)
	_check(braced.contains("func _on_button_pressed(index: int) -> void {"), ".gdb: the callback is written with braces")
	_check(braced.count("func _on_timeout") == 1, ".gdb: an existing callback is not added again")
	_check(braced.count("func _on_inner") == 1 and braced.count("_on_button_pressed") == 1, ".gdb: one new function")
	_check(_parses("res://player.gdb"), ".gdb: the file still parses")

	var indented := await _add_callbacks("res://player.gd")
	_check(indented.contains("func _on_button_pressed(index: int) -> void:\n"), ".gd: the callback is indented as before")
	_check(indented.count("func _on_timeout") == 1, ".gd: an existing callback is not added again")
	_check(_parses("res://player.gd"), ".gd: the file still parses")

	print("GDBSIG DONE fails=%d" % fails)
	get_tree().quit(0 if fails == 0 else 1)
