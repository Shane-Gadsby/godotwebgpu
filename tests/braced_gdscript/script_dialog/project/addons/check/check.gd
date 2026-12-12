@tool
extends EditorPlugin

var OUT := OS.get_environment("SHOTS_DIR").path_join("")
var dlg: ScriptCreateDialog
var fails := 0

func _find(n: Node, cls: String) -> Array:
	var r := []
	for c in n.get_children(true):
		if c.is_class(cls):
			r.append(c)
		r.append_array(_find(c, cls))
	return r

func _lang_menu() -> OptionButton:
	for ob in _find(dlg, "OptionButton"):
		for i in ob.item_count:
			if ob.get_item_text(i).contains("GDScript"):
				return ob
	return null

func _path_edit() -> LineEdit:
	for le in _find(dlg, "LineEdit"):
		if le.text.begins_with("res://"):
			return le
	return null

func _check(cond: bool, what: String) -> void:
	print(("GDBDLG PASS " if cond else "GDBDLG FAIL ") + what)
	if not cond:
		fails += 1

func _shot(name: String) -> void:
	if OS.get_environment("SHOTS_DIR").is_empty():
		return
	await get_tree().process_frame
	await get_tree().process_frame
	await get_tree().create_timer(0.4).timeout
	OS.execute("import", ["-window", "root", OUT + name + ".png"])

func _ready() -> void:
	await get_tree().create_timer(2.0).timeout
	dlg = ScriptCreateDialog.new()
	EditorInterface.get_base_control().add_child(dlg)
	dlg.config("Node", "res://player.gd")
	dlg.popup_centered()
	await get_tree().create_timer(0.5).timeout
	var ob := _lang_menu()
	var items := []
	for i in ob.item_count:
		items.append(ob.get_item_text(i))
	print("GDBDLG items ", items)
	_check(items.has("GDScript") and items.has("Braced GDScript"), "both entries listed")
	var gd := items.find("GDScript")
	var gdb := items.find("Braced GDScript")
	ob.show_popup()
	await _shot("dropdown_open")
	ob.get_popup().hide()
	ob.select(gdb); ob.item_selected.emit(gdb)
	await get_tree().process_frame
	_check(_path_edit().text.ends_with("player.gdb"), "Braced GDScript proposes .gdb: " + _path_edit().text)
	await _shot("braced_selected")
	ob.show_popup()
	await _shot("dropdown_open_braced")
	ob.get_popup().hide()
	ob.select(gd); ob.item_selected.emit(gd)
	await get_tree().process_frame
	_check(_path_edit().text.ends_with("player.gd"), "GDScript proposes .gd: " + _path_edit().text)
	# Typing a .gdb path selects the braced entry.
	_path_edit().text = "res://typed.gdb"; _path_edit().text_changed.emit("res://typed.gdb")
	await get_tree().process_frame
	_check(ob.get_item_text(ob.selected) == "Braced GDScript", "typed .gdb selects Braced GDScript")
	# Create a braced script.
	_path_edit().text = "res://made.gdb"; _path_edit().text_changed.emit("res://made.gdb")
	await get_tree().create_timer(0.3).timeout
	dlg.get_ok_button().pressed.emit()
	await get_tree().create_timer(0.5).timeout
	var src := FileAccess.get_file_as_string("res://made.gdb")
	print("GDBDLG made.gdb:\n", src)
	_check(src.contains("{") and src.contains("}"), "created file is braced")
	print("GDBDLG DONE fails=", fails)
	get_tree().quit(1 if fails else 0)
