@tool
extends EditorPlugin
# Previews the theme variants of the project in a windowed editor: Project > Tools > Preview Theme Variant offers what the style sheet
# has blocks for, choosing one changes the edited scene's native Controls (and the HtmlView page) in the editor alone, a size
# makes the rem larger, and nothing of it reaches the saved scene or theme. Prints "[TV-EDIT] <check> PASS|FAIL ..." per check
# and "[TV-EDIT] DONE <failures>", then quits. TV_OUT (a folder) turns on screenshots, TV_SLOW=1 pauses between steps for a video.

var failures := 0
var out_dir := OS.get_environment("TV_OUT")
var slow := OS.get_environment("TV_SLOW") == "1"


func _enter_tree() -> void:
	if "--import" in OS.get_cmdline_args():
		return
	_run.call_deferred()


func _frames(count := 3) -> void:
	for i in count:
		await get_tree().process_frame


func _seconds(seconds: float) -> void:
	await get_tree().create_timer(seconds).timeout


func _pause(seconds := 1.2) -> void:
	await _frames(4)
	if slow:
		await _seconds(seconds)


func _check(name: String, ok: bool, detail := "") -> void:
	print("[TV-EDIT] %s %s %s" % [name, "PASS" if ok else "FAIL", detail])
	if not ok:
		failures += 1


func _find_all(node: Node, cls: String, out: Array) -> Array:
	if node.get_class() == cls or node.is_class(cls):
		out.push_back(node)
	for child in node.get_children(true):
		_find_all(child, cls, out)
	return out


func _shot(name: String) -> void:
	if out_dir.is_empty():
		return
	await _frames(6)
	OS.execute("import", ["-window", "root", out_dir.path_join(name + ".png")])


func _near(a: Color, b: Color) -> bool:
	return absf(a.r - b.r) < 0.01 and absf(a.g - b.g) < 0.01 and absf(a.b - b.b) < 0.01


func _menu() -> PopupMenu:
	var found := EditorInterface.get_base_control().find_children("ThemeVariantPreview", "PopupMenu", true, false)
	return found[0] if not found.is_empty() else null


# What the menu lists, with its checks: a name, or "" for the separator.
func _items(menu: PopupMenu) -> Array:
	var out := []
	for i in menu.item_count:
		out.push_back(menu.get_item_text(i))
	return out


func _choose(menu: PopupMenu, text_starts: String) -> bool:
	menu.about_to_popup.emit() # what opening it does: the entries are made from the sheets as they are now
	for i in menu.item_count:
		if menu.get_item_text(i).begins_with(text_starts) and not menu.is_item_separator(i):
			menu.id_pressed.emit(menu.get_item_id(i))
			return true
	return false


func _checked(menu: PopupMenu) -> Array:
	var out := []
	menu.about_to_popup.emit()
	for i in menu.item_count:
		if menu.is_item_checked(i):
			out.push_back(menu.get_item_text(i))
	return out


func _run() -> void:
	await _seconds(4.0) # the editor finishes opening
	var scene_path := "res://main.tscn"
	var before_theme := FileAccess.get_file_as_string("res://theme.tres")
	var before_css := FileAccess.get_file_as_string("res://style.css")
	EditorInterface.open_scene_from_path(scene_path)
	await _seconds(2.0)
	EditorInterface.set_main_screen_editor("2D")
	await _seconds(1.0)
	# The editor writes a scene its own way: this save is what a later one is compared with.
	EditorInterface.save_scene()
	await _seconds(1.0)
	var before_scene := FileAccess.get_file_as_string(scene_path)
	var root := EditorInterface.get_edited_scene_root()
	_check("the scene is open", root != null)
	var menu := _menu()
	_check("Project > Tools has Preview Theme Variant", menu != null)
	if menu == null or root == null:
		print("[TV-EDIT] DONE ", failures + 1)
		get_tree().quit(1)
		return
	menu.about_to_popup.emit()
	var texts := _items(menu)
	_check("the menu offers the sheet's variants", texts.has("dark") and texts.has("high-contrast") and texts.has("colour-blind") and texts.has("Project Default (light)"), str(texts))
	_check("it offers the root font sizes", texts.has("150%") and texts.has("200%"), str(texts))
	_check("the project's own is checked at the start", _checked(menu).size() == 2 and _checked(menu)[0].begins_with("Project Default"), str(_checked(menu)))

	var title: Label = root.get_node("Scroll/Margin/Outer/Row/Native/VBox/Title")
	var background: ColorRect = root.get_node("Background")
	var button: Button = root.get_node("Scroll/Margin/Outer/Row/Native/VBox/Buttons/Plain")
	var page: HtmlView = root.get_node("Scroll/Margin/Outer/Row/Page")
	await _pause()
	await _shot("editor_default")
	_check("default: the title is the sheet's accent", _near(title.get_theme_color("font_color"), Color("#2660d6")))

	_check("choosing dark works", _choose(menu, "dark"))
	await _pause()
	_check("dark: the title follows", _near(title.get_theme_color("font_color"), Color("#5b92ff")))
	_check("dark: the linked ColorRect follows", _near(background.color, Color("#14161c")))
	page.update_now()
	_check("dark: the page follows", page.get_element_by_id("note").get_computed_style("border-left-color") == "rgb(91, 146, 255)", page.get_element_by_id("note").get_computed_style("border-left-color"))
	_check("dark is checked", _checked(menu).has("dark"), str(_checked(menu)))
	_check("the project's own is not", not _checked(menu)[0].begins_with("Project Default"), str(_checked(menu)))
	await _shot("editor_dark")

	_check("choosing high-contrast works", _choose(menu, "high-contrast"))
	await _pause()
	_check("high-contrast: the title follows", _near(title.get_theme_color("font_color"), Color("#ffe600")))
	_check("high-contrast: the background is black", _near(background.color, Color(0, 0, 0)))
	await _shot("editor_high_contrast")

	_check("choosing colour-blind works", _choose(menu, "colour-blind"))
	await _pause()
	_check("colour-blind: the title follows", _near(title.get_theme_color("font_color"), Color("#0072b2")))

	var size_before := button.get_theme_font_size("font_size")
	_check("choosing 200% works", _choose(menu, "200%"))
	await _pause()
	_check("200%%: the Button's text is twice as large (%d to %d)" % [size_before, button.get_theme_font_size("font_size")], button.get_theme_font_size("font_size") == size_before * 2)
	page.update_now()
	_check("200%: the page's rem is twice as large", page.get_element_by_id("note").get_computed_style("font-size") == "30px", page.get_element_by_id("note").get_computed_style("font-size"))
	await _shot("editor_large")

	_check("choosing the project's own variant works", _choose(menu, "Project Default ("))
	await _pause()
	_check("project default: the title is the accent again", _near(title.get_theme_color("font_color"), Color("#2660d6")))
	_check("choosing the project's own size works", _choose(menu, "Project Default (1"))
	await _pause()
	_check("project default size: the Button is as large as at the start", button.get_theme_font_size("font_size") == size_before)

	# The preview is the editor's: choosing and going back leaves the files as they were, and saving the scene writes none of it.
	_choose(menu, "dark")
	await _pause()
	EditorInterface.save_scene()
	await _seconds(1.0)
	var after_scene := FileAccess.get_file_as_string(scene_path)
	_check("the saved scene is as it was", after_scene == before_scene)
	if after_scene != before_scene:
		var a := before_scene.split("\n")
		var b := after_scene.split("\n")
		for i in mini(a.size(), b.size()):
			if a[i] != b[i]:
				print("[TV-EDIT] first difference, line %d: '%s' became '%s'" % [i + 1, a[i], b[i]])
				break
	_check("the theme is as it was", FileAccess.get_file_as_string("res://theme.tres") == before_theme)
	_check("the style sheet is as it was", FileAccess.get_file_as_string("res://style.css") == before_css)
	_choose(menu, "Project Default (")
	await _pause()

	print("[TV-EDIT] DONE ", failures)
	get_tree().quit(1 if failures else 0)
