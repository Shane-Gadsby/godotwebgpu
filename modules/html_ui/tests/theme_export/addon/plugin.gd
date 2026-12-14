@tool
extends EditorPlugin
# Drives the editor's "Export as Stylesheet..." actions: right-click a Theme in the FileSystem dock, the Theme editor's button, and
# the Create menu's "Stylesheet from the Default Theme...". Each still is a grab of the editor's own viewport (the editor runs with
# --single-window, so menus and dialogs are drawn in it). It prints "[THEME-EXPORT] <check> PASS|FAIL" and "[THEME-EXPORT] DONE <failures>".
# THEME_EXPORT_SHOTS names the folder for the stills.

var failures := 0
var shots := ""


func _enter_tree() -> void:
	if "--import" in OS.get_cmdline_args():
		return
	shots = OS.get_environment("THEME_EXPORT_SHOTS")
	_run.call_deferred()


func _frames(count := 3) -> void:
	for i in count:
		await get_tree().process_frame


func _seconds(s: float) -> void:
	await get_tree().create_timer(s).timeout


func _check(name: String, ok: bool, detail := "") -> void:
	print("[THEME-EXPORT] %s %s %s" % [name, "PASS" if ok else "FAIL", detail])
	if not ok:
		failures += 1


func _find_all(node: Node, cls: String, out: Array) -> Array:
	if node.is_class(cls):
		out.push_back(node)
	for child in node.get_children(true):
		_find_all(child, cls, out)
	return out


func _shot(name: String) -> void:
	if shots.is_empty():
		return
	await _frames(6)
	EditorInterface.get_base_control().get_viewport().get_texture().get_image().save_png(shots.path_join(name + ".png"))


# The visible popup menu that has an entry of this text, and the entry.
func _popup_with(text: String) -> Array:
	for popup: PopupMenu in _find_all(get_tree().root, "PopupMenu", []):
		for i in popup.item_count:
			if popup.get_item_text(i) == text:
				return [popup, i]
	return []


func _visible_dialog(cls: String) -> Node:
	for d in _find_all(get_tree().root, cls, []):
		if d is Window and d.visible:
			return d
	return null


func _wait_for_dialog(cls: String, seconds := 15.0) -> Node:
	var waited := 0.0
	while waited < seconds:
		var d := _visible_dialog(cls)
		if d != null:
			return d
		await _seconds(0.25)
		waited += 0.25
	return null


func _theme_item(tree: Tree, file_name: String) -> TreeItem:
	var stack: Array[TreeItem] = []
	var root := tree.get_root()
	if root == null:
		return null
	stack.push_back(root)
	while not stack.is_empty():
		var item: TreeItem = stack.pop_back()
		if item.get_text(0) == file_name:
			return item
		var child := item.get_first_child()
		while child != null:
			stack.push_back(child)
			child = child.get_next()
	return null


func _make_theme() -> Theme:
	var theme := Theme.new()
	var normal := StyleBoxFlat.new()
	normal.bg_color = Color("#2b3340")
	normal.set_border_width_all(2)
	normal.border_color = Color("#4f8cff")
	normal.set_corner_radius_all(6)
	normal.set_content_margin_all(8)
	var hover := normal.duplicate()
	hover.bg_color = Color("#37445a")
	theme.set_stylebox("normal", "Button", normal)
	theme.set_stylebox("hover", "Button", hover)
	theme.set_color("font_color", "Button", Color("#e6e9ef"))
	theme.set_color("font_hover_color", "Button", Color.WHITE)
	theme.set_constant("h_separation", "Button", 8)
	theme.set_font_size("font_size", "Button", 17)
	theme.set_type_variation("DangerButton", "Button")
	var danger := normal.duplicate()
	danger.bg_color = Color("#e5484d")
	theme.set_stylebox("normal", "DangerButton", danger)
	var image := Image.create_empty(16, 16, false, Image.FORMAT_RGBA8)
	image.fill(Color("#4f8cff"))
	theme.set_icon("icon", "Button", ImageTexture.create_from_image(image))
	theme.default_font_size = 16
	return theme


func _run() -> void:
	await _seconds(2.5)
	var failures_before := failures
	var theme := _make_theme()
	ResourceSaver.save(theme, "res://my_theme.tres")
	EditorInterface.get_resource_filesystem().scan()
	await _seconds(2.0)
	EditorInterface.select_file("res://my_theme.tres")
	await _frames(10)

	# 1. Right-click the theme in the FileSystem dock.
	var dock := EditorInterface.get_file_system_dock()
	var tree: Tree = null
	for t: Tree in _find_all(dock, "Tree", []):
		if _theme_item(t, "my_theme.tres") != null:
			tree = t
	_check("the FileSystem dock lists my_theme.tres", tree != null)
	if tree == null:
		_done()
		return
	var item := _theme_item(tree, "my_theme.tres")
	tree.set_selected(item, 0)
	await _frames(3)
	tree.item_mouse_selected.emit(tree.get_item_area_rect(item, 0).position + Vector2(20, 8), MOUSE_BUTTON_RIGHT)
	await _frames(8)
	var entry := _popup_with("Export as Stylesheet...")
	_check("the file's menu has Export as Stylesheet...", not entry.is_empty())
	await _shot("1_filesystem_menu")
	if entry.is_empty():
		_done()
		return
	var popup: PopupMenu = entry[0]
	popup.id_pressed.emit(popup.get_item_id(entry[1]))
	popup.hide()
	await _frames(5)

	var file_dialog := await _wait_for_dialog("EditorFileDialog")
	_check("a save dialog asks where the sheet goes", file_dialog != null)
	if file_dialog == null:
		_done()
		return
	_check("it suggests the theme's name with .css", file_dialog.current_path == "res://my_theme.css", file_dialog.current_path)
	await _shot("2_save_dialog")
	file_dialog.get_ok_button().pressed.emit()
	var result := await _wait_for_dialog("AcceptDialog")
	_check("a result dialog says what was written", result != null)
	await _frames(10)
	await _shot("3_result_dialog")
	_check("the sheet is written", FileAccess.file_exists("res://my_theme.css"))
	_check("and the resources beside it", DirAccess.dir_exists_absolute("res://my_theme_assets"))
	var css := FileAccess.get_file_as_string("res://my_theme.css")
	_check("the sheet names the type and the variation", css.contains("Button") and css.contains("Button.DangerButton"))
	if result != null:
		# Open Style Sheet is the second button.
		for b: Button in _find_all(result, "Button", []):
			if b.text == "Open Style Sheet":
				b.pressed.emit()
		await _seconds(1.5)
		await _shot("4_sheet_opened")

	# 2. The Theme editor's button.
	EditorInterface.edit_resource(load("res://my_theme.tres"))
	await _frames(40)
	var export_button: Button = null
	for b: Button in _find_all(get_tree().root, "Button", []):
		if b.text == "Export as Stylesheet...":
			export_button = b
	_check("the Theme editor has an Export as Stylesheet... button", export_button != null)
	if export_button != null:
		# The bottom panel full height, for the still.
		var ev := InputEventKey.new()
		ev.keycode = KEY_F12
		ev.shift_pressed = true
		ev.pressed = true
		Input.parse_input_event(ev)
		await _frames(30)
		await _shot("5_theme_editor")
		var ev2 := InputEventKey.new()
		ev2.keycode = KEY_F12
		ev2.shift_pressed = true
		ev2.pressed = true
		Input.parse_input_event(ev2)
		await _frames(20)
		export_button.pressed.emit()
		var again := await _wait_for_dialog("EditorFileDialog")
		_check("it asks the same", again != null and again.current_path == "res://my_theme.css")
		if again != null:
			again.hide()
			await _frames(5)

	# 3. A starter from Godot's default theme, from the Create menu.
	var root_item := tree.get_root()
	tree.set_selected(root_item, 0)
	await _frames(3)
	tree.item_mouse_selected.emit(tree.get_item_area_rect(root_item, 0).position + Vector2(20, 8), MOUSE_BUTTON_RIGHT)
	await _frames(8)
	var starter := _popup_with("Stylesheet from the Default Theme...")
	_check("the Create menu has Stylesheet from the Default Theme...", not starter.is_empty())
	if not starter.is_empty():
		var sub: PopupMenu = starter[0]
		# Show the menu it is in, beside the item that opens it.
		var parent_menu: PopupMenu = sub.get_parent() as PopupMenu
		if parent_menu != null:
			for i in parent_menu.item_count:
				if parent_menu.get_item_submenu_node(i) == sub:
					parent_menu.set_focused_item(i)
					sub.popup(Rect2i(parent_menu.position + Vector2i(parent_menu.size.x, 8 + i * 24), Vector2i.ZERO))
		await _frames(6)
		await _shot("6_create_menu")
		sub.id_pressed.emit(sub.get_item_id(starter[1]))
		sub.hide()
		if parent_menu != null:
			parent_menu.hide()
		await _frames(5)
		var starter_dialog := await _wait_for_dialog("EditorFileDialog")
		_check("it asks where the starter goes", starter_dialog != null and starter_dialog.current_path == "res://default_theme.css", "" if starter_dialog == null else starter_dialog.current_path)
		if starter_dialog != null:
			starter_dialog.get_ok_button().pressed.emit()
			var done := await _wait_for_dialog("AcceptDialog", 40.0)
			_check("the starter is written", done != null)
			await _frames(10)
			await _shot("7_starter_result")
			if done != null:
				done.get_ok_button().pressed.emit()
	await _seconds(1.0)
	_check("default_theme.css exists", FileAccess.file_exists("res://default_theme.css"))

	# The restyled theme for the scene: the default theme's own sheet as the project theme's stylesheet.
	var restyled := Theme.new()
	restyled.stylesheet = load("res://default_theme.css")
	ResourceSaver.save(restyled, "res://restyled.tres")
	_done()


func _done() -> void:
	print("[THEME-EXPORT] DONE %d" % failures)
	get_tree().quit(1 if failures > 0 else 0)
