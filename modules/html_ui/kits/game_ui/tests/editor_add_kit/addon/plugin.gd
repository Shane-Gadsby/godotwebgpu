@tool
extends EditorPlugin
# Opens Project > Tools > Add UI Kit..., picks the Sci-fi look and a folder, presses Add and checks what landed in the project.
# Prints "[ADDKIT] <check> PASS|FAIL" per check and "[ADDKIT] DONE <failures>", then quits. ADDKIT_SHOTS names a folder for stills.

var failures := 0


func _enter_tree() -> void:
	if "--import" in OS.get_cmdline_args():
		return
	_run.call_deferred()


func _frames(n := 3) -> void:
	for i in n:
		await get_tree().process_frame


func _check(name: String, ok: bool, detail := "") -> void:
	print("[ADDKIT] %s %s %s" % [name, "PASS" if ok else "FAIL", detail])
	if not ok:
		failures += 1


func _find_all(node: Node, cls: String, out: Array) -> Array:
	if node.is_class(cls):
		out.push_back(node)
	for child in node.get_children(true):
		_find_all(child, cls, out)
	return out


func _shot(name: String) -> void:
	var dir := OS.get_environment("ADDKIT_SHOTS")
	if dir.is_empty():
		return
	await _frames(6)
	EditorInterface.get_base_control().get_viewport().get_texture().get_image().save_png(dir.path_join(name + ".png"))


func _run() -> void:
	await get_tree().create_timer(2.0).timeout
	var base := EditorInterface.get_base_control()
	var menu: PopupMenu
	var index := -1
	for p in _find_all(base, "PopupMenu", []):
		for i in p.item_count:
			if p.get_item_text(i) == "Add UI Kit...":
				menu = p
				index = i
	_check("the menu item exists", menu != null)
	if menu == null:
		_done()
		return
	(menu.get_item_metadata(index) as Callable).call()
	await _frames(8)
	var dialog: ConfirmationDialog
	for d in _find_all(base, "ConfirmationDialog", []):
		if d.title == "Add UI Kit" and d.visible:
			dialog = d
	_check("the dialog opens", dialog != null)
	if dialog == null:
		_done()
		return
	await _shot("dialog")
	var edits := _find_all(dialog, "LineEdit", [])
	var options := _find_all(dialog, "OptionButton", [])
	_check("the folder starts at res://ui_kit", edits[0].text == "res://ui_kit", edits[0].text)
	edits[0].text = "res://game_ui"
	options[0].select(1)
	var ok := dialog.get_ok_button()
	ok.pressed.emit()
	await _frames(8)
	await _shot("added")
	print("[ADDKIT] res root: ", DirAccess.get_directories_at("res://"))
	_check("the kit is in the folder", FileAccess.file_exists("res://game_ui/kit.gd") and FileAccess.file_exists("res://game_ui/screens/settings.html"))
	_check("tokens.css is the Sci-fi look", FileAccess.get_file_as_string("res://game_ui/tokens.css").contains("JetBrains Mono"))
	_check("the theme names the new folder", FileAccess.get_file_as_string("res://game_ui/theme.tres").contains("res://game_ui/ui.css"))
	_check("the project theme is set", ProjectSettings.get_setting("gui/theme/custom", "") == "res://game_ui/theme.tres")
	_done()


func _done() -> void:
	print("[ADDKIT] DONE ", failures)
	get_tree().quit(failures)
