@tool
extends EditorPlugin
# Links inspector properties to style sheet variables in a windowed editor: the inspector offers the variables that fit a size, a
# stylebox's corner radius and a font, a click links, the row reads as linked, edits of the style sheet move the value, Unlink keeps
# it, undo and the saved scene. Prints "[SL-TEST] <check> PASS|FAIL ..." per check and "[SL-TEST] DONE <failures>", then quits.
# SL_OUT (a folder) turns on screenshots, SL_SLOW=1 pauses between steps for a video.

var failures := 0
var out_dir := OS.get_environment("SL_OUT")
var slow := OS.get_environment("SL_SLOW") == "1"


func _enter_tree() -> void:
	if "--import" in OS.get_cmdline_args():
		return
	_run.call_deferred()


func _frames(count := 3) -> void:
	for i in count:
		await get_tree().process_frame


func _seconds(seconds: float) -> void:
	await get_tree().create_timer(seconds).timeout


func _pause(seconds := 0.9) -> void:
	await _frames(3)
	if slow:
		await _seconds(seconds)


func _check(name: String, ok: bool, detail := "") -> void:
	print("[SL-TEST] %s %s %s" % [name, "PASS" if ok else "FAIL", detail])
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
	await _frames(5)
	# The whole display: the lists are windows of their own, which the editor's viewport does not hold.
	OS.execute("import", ["-window", "root", out_dir.path_join(name + ".png")])


# A real pointer click at a point of a window (its own coordinates): the list is a window of its own, not embedded.
func _click_at(window: Window, at: Vector2) -> void:
	if window != get_tree().root and not window.is_embedded():
		# A window of its own: the display's pointer, as a user's.
		var screen := Vector2(window.position) + at
		OS.execute("xdotool", ["mousemove", "--sync", str(int(screen.x)), str(int(screen.y))])
		await _frames(3)
		OS.execute("xdotool", ["click", "1"])
		await _frames(8)
		return
	var move := InputEventMouseMotion.new()
	move.position = at
	move.global_position = at
	if is_instance_valid(window):
		window.push_input(move, true)
	await _frames(2)
	for pressed in [true, false]:
		var click := InputEventMouseButton.new()
		click.button_index = MOUSE_BUTTON_LEFT
		click.pressed = pressed
		click.position = at
		click.global_position = at
		click.button_mask = MOUSE_BUTTON_MASK_LEFT if pressed else 0
		if is_instance_valid(window): # The click that links frees the list it was made in.
			window.push_input(click, true)
		await _frames(2)
	await _frames(5)


func _click(control: Control) -> void:
	var inspector := EditorInterface.get_inspector()
	if control.get_window() == get_tree().root and inspector.is_ancestor_of(control):
		inspector.ensure_control_visible(control)
		await _frames(4)
	await _click_at(control.get_window(), control.get_global_rect().get_center())


func _row_of(node: Node) -> Object:
	var p := node
	while p and not p.has_method("get_edited_property"):
		p = p.get_parent()
	return p


# The link button of a property's row (the icon at the right edge).
func _button_for(prop: String) -> Button:
	for b: Button in _find_all(EditorInterface.get_inspector(), "StylesheetLinkButton", []):
		var row := _row_of(b)
		if row and str(row.get_edited_property()) == prop and not b.text.contains("("):
			return b
	return null


# The line under a linked row that names the variable and its value.
func _chip_for(prop: String) -> Button:
	for b: Button in _find_all(EditorInterface.get_inspector(), "StylesheetLinkButton", []):
		var row := _row_of(b)
		if row and str(row.get_edited_property()) == prop and b.text.contains("("):
			return b
	return null


# The button of one component of a vector row (position's x): it is named by the component.
func _component_button(prop: String, component: String) -> Button:
	for b: Button in _find_all(EditorInterface.get_inspector(), "StylesheetLinkButton", []):
		var row := _row_of(b)
		if row and str(row.get_edited_property()) == prop and b.text == component:
			return b
	return null


func _popup_of(button: Button) -> Window:
	for c in button.get_children():
		if c.get_class() == "StylesheetLinkPopup":
			return c
	return null


func _items(popup: Window) -> Array:
	var out := []
	var trees := _find_all(popup, "Tree", [])
	if trees.is_empty():
		return out
	var tree: Tree = trees[0]
	var root := tree.get_root()
	if root == null:
		return out
	for category in root.get_children():
		for item in category.get_children():
			out.push_back(item)
	return out


func _item_named(popup: Window, name: String) -> TreeItem:
	for item: TreeItem in _items(popup):
		if item.get_text(0) == name or item.get_text(0).ends_with(name):
			return item
	return null


func _names(popup: Window) -> Array:
	var out := []
	for item: TreeItem in _items(popup):
		out.push_back(item.get_text(0))
	return out


# Picks the item with a real click on its row.
func _click_item(popup: Window, item: TreeItem) -> void:
	var tree: Tree = _find_all(popup, "Tree", [])[0]
	tree.scroll_to_item(item)
	await _frames(3)
	var rect := tree.get_item_area_rect(item, 0)
	await _click_at(tree.get_window(), tree.get_global_rect().position + rect.position + Vector2(rect.size.x * 0.3, rect.size.y * 0.5))
	await _frames(3)


func _write(path: String, text: String, rescan := false) -> void:
	# The editor looks at the files again only some time after the last time it did.
	await _seconds(1.5)
	var f := FileAccess.open(path, FileAccess.WRITE)
	f.store_string(text)
	f.close()
	# The editor looks for changes when it gets the focus back: what switching from an outside editor does.
	get_tree().root.propagate_notification(Node.NOTIFICATION_APPLICATION_FOCUS_IN)
	# A file no resource uses is noticed by a rescan (the script editor's save does it).
	if rescan:
		EditorInterface.get_resource_filesystem().update_file(path)


func _wait_for(condition: Callable, frames := 200) -> bool:
	for i in frames:
		if condition.call():
			return true
		await _frames(2)
	return condition.call()


# Scrolls the inspector so a property's row sits in the middle (for the stills).
func _center(prop: String) -> void:
	var b := _button_for(prop)
	if b == null:
		return
	var inspector := EditorInterface.get_inspector()
	inspector.ensure_control_visible(b)
	await _frames(3)
	var offset := b.get_global_rect().position.y - inspector.get_global_rect().position.y - inspector.size.y * 0.35
	inspector.scroll_vertical += int(offset)
	await _frames(4)


func _show(node: Object) -> void:
	if node is Node:
		EditorInterface.edit_node(node)
	else:
		EditorInterface.edit_resource(node)
	await _frames(12)
	EditorInterface.get_inspector().expand_all_folding()
	await _frames(6)


func _run() -> void:
	await _seconds(2.0)
	var fs := EditorInterface.get_resource_filesystem()
	while fs.is_scanning():
		await _frames(5)
	# The first scan of the style sheets reaches the inspector a moment after the editor started.
	await _seconds(2.5)
	EditorInterface.open_scene_from_path("res://main.tscn")
	await _frames(20)
	var root := EditorInterface.get_edited_scene_root()
	var title: Label = root.get_node("Title")
	var original_css := FileAccess.get_file_as_string("res://theme.css")
	var original_extra := FileAccess.get_file_as_string("res://extra.css")

	await _show(title)
	var size_button := _button_for("theme_override_font_sizes/font_size")
	_check("the font size row has a link button", size_button != null)
	_check("a row that takes no number has none (an enum)", _button_for("horizontal_alignment") == null)
	_check("a row for a font has one", _button_for("theme_override_fonts/font") != null)
	_check("a unitless row has one (visible_ratio)", _button_for("visible_ratio") != null)
	await _shot("00-inspector-rows")
	await _pause()
	if size_button == null:
		print("[SL-TEST] DONE %d" % (failures + 1))
		get_tree().quit(1)
		return

	# ---- a size ----
	await _center("theme_override_font_sizes/font_size")
	await _click(size_button)
	var popup := _popup_of(size_button)
	_check("the list opens", popup != null and popup.visible)
	var names := _names(popup)
	_check("it lists the lengths: --radius, --pad, --size-lg, --size-sm, and the other sheet's --extra-gap", names.has("--radius") and names.has("--pad") and names.has("--size-lg") and names.has("--size-sm") and names.has("--extra-gap"), str(names))
	# A theme constant or font size reads a bare number too (262), so --ratio is offered; a colour, a family or an angle never.
	_check("it does not list a colour, a font or an angle", not (names.has("--accent") or names.has("--font-body") or names.has("--tilt")), str(names))
	await _shot("01-size-list")
	await _pause()
	var item := _item_named(popup, "--size-lg")
	_check("--size-lg is there with its value", item != null and item.get_text(1).contains("1.5rem") and item.get_text(1).contains("24 px"), item.get_text(1) if item else "")
	if item:
		await _click_item(popup, item)
	_check("picking links: the size is 24", title.get_theme_font_size("font_size") == 24, str(title.get_theme_font_size("font_size")))
	_check("... the link is stored on the node", title.has_meta("_stylesheet_links") and str(title.get_meta("_stylesheet_links").get("theme_override_font_sizes/font_size", "")) == "var(--size-lg)", str(title.get_meta("_stylesheet_links", {})))
	_check("... and as 262's override link", title.get_theme_override_link(Theme.DATA_TYPE_FONT_SIZE, "font_size") == "var(--size-lg)")
	await _show(title)
	size_button = _button_for("theme_override_font_sizes/font_size")
	var chip := _chip_for("theme_override_font_sizes/font_size")
	_check("the row shows the variable and its value on a line under it", chip != null and chip.text.begins_with("var(--size-lg)") and chip.text.ends_with("24"), chip.text if chip else "")
	_check("... and is read only", size_button != null and _row_of(size_button).is_read_only())
	await _center("theme_override_font_sizes/font_size")
	await _shot("02-size-linked")
	await _pause()

	# ---- the sheet changes ----
	await _write("res://theme.css", original_css.replace("--size-lg: 1.5rem;", "--size-lg: 2rem;"))
	_check("editing the style sheet moves the linked size (24 to 32)", await _wait_for(func(): return title.get_theme_font_size("font_size") == 32), str(title.get_theme_font_size("font_size")))
	_check("... and so does the line under the row (24 to 32)", await _wait_for(func(): return _chip_for("theme_override_font_sizes/font_size") != null and _chip_for("theme_override_font_sizes/font_size").text.ends_with("32")), _chip_for("theme_override_font_sizes/font_size").text if _chip_for("theme_override_font_sizes/font_size") else "")
	await _center("theme_override_font_sizes/font_size")
	await _shot("03-size-followed")

	# ---- a variable of a sheet no Theme uses: followed in the editor ----
	var gap_button := _button_for("theme_override_constants/line_spacing")
	_check("a constant's row has a button too", gap_button != null)
	if gap_button:
		await _click(gap_button)
		var gap_popup := _popup_of(gap_button)
		var gap_item := _item_named(gap_popup, "--extra-gap")
		_check("--extra-gap is listed", gap_item != null)
		if gap_item:
			await _click_item(gap_popup, gap_item)
		_check("it links (5)", title.get_theme_constant("line_spacing") == 5, str(title.get_theme_constant("line_spacing")))
		await _show(title)
		gap_button = _button_for("theme_override_constants/line_spacing")
		_check("its tooltip says it is followed in the editor only", gap_button != null and gap_button.tooltip_text.contains("editor only"), gap_button.tooltip_text if gap_button else "")
		await _write("res://extra.css", original_extra.replace("--extra-gap: 5px;", "--extra-gap: 9px;"), true)
		_check("it follows that sheet's edit (5 to 9)", await _wait_for(func(): return title.get_theme_constant("line_spacing") == 9), str(title.get_theme_constant("line_spacing")))
		await _write("res://extra.css", original_extra, true)

	# ---- undo and redo ----
	var history := EditorInterface.get_editor_undo_redo()
	var undo_redo := history.get_history_undo_redo(history.get_object_history_id(title))
	undo_redo.undo()
	await _frames(6)
	undo_redo.undo()
	await _frames(6)
	await _show(title)
	size_button = _button_for("theme_override_font_sizes/font_size")
	_check("undo unlinks and gives the size back (14)", title.get_theme_font_size("font_size") == 14 and size_button != null and _chip_for("theme_override_font_sizes/font_size") == null, str(title.get_theme_font_size("font_size")))
	undo_redo.redo()
	await _frames(6)
	await _show(title)
	size_button = _button_for("theme_override_font_sizes/font_size")
	_check("redo links again (32)", title.get_theme_font_size("font_size") == 32 and _chip_for("theme_override_font_sizes/font_size") != null, str(title.get_theme_font_size("font_size")))

	# ---- a font ----
	var font_button := _button_for("theme_override_fonts/font")
	await _center("theme_override_fonts/font")
	await _click(font_button)
	var font_popup := _popup_of(font_button)
	var font_names := _names(font_popup)
	_check("the font list has the family variables and the @font-face", font_names.has("--font-body") and font_names.has("--font-mono") and font_names.has("@font-face  Brand"), str(font_names))
	_check("it has no length or colour", not (font_names.has("--radius") or font_names.has("--accent")), str(font_names))
	await _shot("04-font-list")
	await _pause()
	var font_item := _item_named(font_popup, "--font-body")
	if font_item:
		await _click_item(font_popup, font_item)
	var font := title.get_theme_font("font")
	_check("picking links the font: a SystemFont of Noto Sans, sans-serif", font is SystemFont and font.font_names[0] == "Noto Sans", str(font))
	await _show(title)
	font_button = _button_for("theme_override_fonts/font")
	_check("its row is linked", font_button != null and _row_of(font_button).is_read_only() and font_button.tooltip_text.begins_with("Linked to var(--font-body)"), font_button.tooltip_text if font_button else "")
	await _center("theme_override_fonts/font")
	await _shot("05-font-linked")
	await _pause()

	# ---- a stylebox's corner radius ----
	var box: StyleBoxFlat = root.get("theme_override_styles/panel")
	await _show(box)
	var radius_button := _button_for("corner_radius_top_left")
	_check("a stylebox's corner radius row has a button", radius_button != null)
	if radius_button:
		await _click(radius_button)
		var radius_popup := _popup_of(radius_button)
		var radius_item := _item_named(radius_popup, "--radius")
		_check("--radius is listed", radius_item != null)
		if radius_item:
			await _click_item(radius_popup, radius_item)
		_check("the corner radius is 12", box.corner_radius_top_left == 12, str(box.corner_radius_top_left))
		await _write("res://theme.css", FileAccess.get_file_as_string("res://theme.css").replace("--radius: 12px;", "--radius: 20px;"))
		_check("the stylebox follows an edit (12 to 20)", await _wait_for(func(): return box.corner_radius_top_left == 20), str(box.corner_radius_top_left))
		await _show(box)
		await _center("corner_radius_top_left")
		await _shot("06-stylebox-linked")
		await _pause()

	# ---- saving ----
	EditorInterface.save_scene()
	await _seconds(1.0)
	var saved := FileAccess.get_file_as_string("res://main.tscn")
	_check("the saved scene has the links beside the values", saved.contains("metadata/_stylesheet_links") and saved.contains("var(--size-lg)") and saved.contains("var(--radius)") and saved.contains("theme_override_font_sizes/font_size = 32"), saved)
	EditorInterface.reload_scene_from_path("res://main.tscn")
	await _frames(30)
	root = EditorInterface.get_edited_scene_root()
	title = root.get_node("Title")
	_check("a reloaded scene keeps the links", title.has_meta("_stylesheet_links") and title.get_theme_font_size("font_size") == 32)

	# ---- unlinking keeps the value ----
	await _show(title)
	size_button = _button_for("theme_override_font_sizes/font_size")
	await _click(size_button)
	popup = _popup_of(size_button)
	var unlink: Button = null
	for b: Button in _find_all(popup, "Button", []):
		if b.text.begins_with("Unlink") and b.is_visible_in_tree():
			unlink = b
	_check("the list of a linked row offers Unlink, naming the value it keeps", unlink != null and unlink.text.contains("32"), unlink.text if unlink else "")
	await _shot("07-unlink-offered")
	await _pause()
	if unlink:
		await _click(unlink)
	await _show(title)
	size_button = _button_for("theme_override_font_sizes/font_size")
	_check("unlinked: the size stays 32 and the row is editable again", title.get_theme_font_size("font_size") == 32 and size_button != null and _chip_for("theme_override_font_sizes/font_size") == null and not _row_of(size_button).is_read_only(), str(title.get_theme_font_size("font_size")) + " links " + str(title.get_meta("_stylesheet_links", {})))
	await _write("res://theme.css", FileAccess.get_file_as_string("res://theme.css").replace("--size-lg: 2rem;", "--size-lg: 3rem;"))
	await _seconds(2.0)
	_check("... and an edit of the sheet no longer moves it", title.get_theme_font_size("font_size") == 32, str(title.get_theme_font_size("font_size")))
	await _center("theme_override_font_sizes/font_size")
	await _shot("08-unlinked")

	# ---- other kinds of node: a sprite, a light and a material (task 326) ----
	var accent := Color("#ff8800")
	var sprite := Sprite2D.new()
	sprite.name = "Sprite"
	root.add_child(sprite)
	sprite.owner = root
	await _show(sprite)
	var modulate_button := _button_for("modulate")
	_check("a sprite's modulate row (a colour) has a link button", modulate_button != null)
	_check("... and its self_modulate row", _button_for("self_modulate") != null)
	if modulate_button:
		await _center("modulate")
		await _click(modulate_button)
		var colour_popup := _popup_of(modulate_button)
		var colour_names := _names(colour_popup)
		_check("the colour list has --accent and no length", colour_names.has("--accent") and not colour_names.has("--radius"), str(colour_names))
		var accent_item := _item_named(colour_popup, "--accent")
		if accent_item:
			await _click_item(colour_popup, accent_item)
		_check("picking links the modulate colour", sprite.modulate.is_equal_approx(accent), str(sprite.modulate))
		await _show(sprite)
		_check("its row reads as linked", _chip_for("modulate") != null and _row_of(_button_for("modulate")).is_read_only())
		await _center("modulate")
		await _shot("09-sprite-linked")

	# ---- a component of a vector (task 323): a sprite's position x follows a length, y keeps its value ----
	sprite.position = Vector2(3, 4)
	await _show(sprite)
	var x_button := _component_button("position", "x")
	_check("a position row has a button for x and one for y", x_button != null and _component_button("position", "y") != null)
	_check("a scale row (no unit to fit) has none", _component_button("scale", "x") == null)
	if x_button:
		await _center("position")
		await _click(x_button)
		var x_popup := _popup_of(x_button)
		var x_names := _names(x_popup)
		_check("the component's list has the lengths, not a colour or a plain number", x_names.has("--radius") and x_names.has("--pad") and not x_names.has("--accent") and not x_names.has("--ratio"), str(x_names))
		var pad_item := _item_named(x_popup, "--pad")
		if pad_item:
			await _click_item(x_popup, pad_item)
		_check("picking links x (8) and y keeps 4", sprite.position == Vector2(8, 4), str(sprite.position))
		_check("the link is stored under position:x", str(sprite.get_meta("_stylesheet_links", {}).get("position:x", "")) == "var(--pad)", str(sprite.get_meta("_stylesheet_links", {})))
		await _show(sprite)
		await _center("position")
		await _shot("12-position-component")
		await _write("res://theme.css", original_css.replace("--pad: 8px;", "--pad: 20px;"))
		_check("editing the style sheet moves x (8 to 20)", await _wait_for(func(): return sprite.position == Vector2(20, 4)), str(sprite.position))
		await _write("res://theme.css", original_css)
		_check("putting the style sheet back moves x back (20 to 8)", await _wait_for(func(): return sprite.position == Vector2(8, 4)), str(sprite.position))
	# A vector's linked component reads as read-only (the others stay editable) and has its line under the row.
	var mover := Node2D.new()
	mover.name = "Mover"
	root.add_child(mover)
	mover.owner = root
	mover.position = Vector2(1, 2)
	ThemeDB.link_property(mover, "position:x", "--pad")
	_check("a script's link of position:x follows the variable (8)", mover.position == Vector2(8, 2), str(mover.position))
	await _show(mover)
	var vector_row := _row_of(_button_for("position"))
	_check("the position row has link buttons for its components", vector_row != null and _button_for("position") != null)
	var component_sliders := _find_all(vector_row, "EditorSpinSlider", []) if vector_row else []
	_check("the linked component x is read-only", component_sliders.size() == 2 and component_sliders[0].read_only, str(component_sliders.size()))
	_check("... and y, which follows nothing, is not", component_sliders.size() == 2 and not component_sliders[1].read_only)
	var vector_chip := _chip_for("position")
	_check("the line under the row names the component, the variable and its value", vector_chip != null and vector_chip.text.begins_with("x: var(--pad)") and vector_chip.text.ends_with("8.0"), vector_chip.text if vector_chip else "")
	await _center("position")
	await _shot("13-vector-component-linked")
	ThemeDB.unlink_property(mover, "position:x")
	await _show(sprite) # another object first: the inspector does not rebuild the rows of the one it already shows
	await _show(mover)
	component_sliders = _find_all(_row_of(_button_for("position")), "EditorSpinSlider", [])
	_check("unlinked: x is editable again and the line is gone", component_sliders.size() == 2 and not component_sliders[0].read_only and _chip_for("position") == null, "%d sliders, x read-only %s, links %s" % [component_sliders.size(), component_sliders[0].read_only if component_sliders.size() > 0 else "-", str(mover.get_meta("_stylesheet_links", {}))])

	var light := OmniLight3D.new()
	light.name = "Light"
	root.add_child(light)
	light.owner = root
	await _show(light)
	_check("a light's colour row has a link button", _button_for("light_color") != null)
	_check("... its energy row (a float)", _button_for("light_energy") != null)
	_check("a row whose unit is not a pixel (omni_range, in metres) has none", _button_for("omni_range") == null)
	var light_button := _button_for("light_color")
	if light_button:
		await _center("light_color")
		await _click(light_button)
		var light_popup := _popup_of(light_button)
		var light_item := _item_named(light_popup, "--accent")
		if light_item:
			await _click_item(light_popup, light_item)
		_check("picking links the light colour", light.light_color.is_equal_approx(accent), str(light.light_color))
		await _show(light)
		await _center("light_color")
		await _shot("10-light-linked")

	# A material is a resource of its own: its rows link as any resource's do.
	var mesh := MeshInstance3D.new()
	mesh.name = "Mesh"
	mesh.mesh = BoxMesh.new()
	var material := StandardMaterial3D.new()
	mesh.material_override = material
	root.add_child(mesh)
	mesh.owner = root
	await _show(material)
	var albedo_button := _button_for("albedo_color")
	_check("a material's albedo colour row has a link button", albedo_button != null)
	if albedo_button:
		await _click(albedo_button)
		var albedo_popup := _popup_of(albedo_button)
		var albedo_item := _item_named(albedo_popup, "--accent")
		if albedo_item:
			await _click_item(albedo_popup, albedo_item)
		_check("picking links the albedo", material.albedo_color.is_equal_approx(accent), str(material.albedo_color))
		await _show(material)
		await _center("albedo_color")
		await _shot("11-material-linked")

	# A script links a property of the sub-resource through its node: the material's own row shows it, in the node's inspector.
	var other := StandardMaterial3D.new()
	mesh.material_override = other
	ThemeDB.link_property(mesh, "material_override:albedo_color", "--accent")
	_check("the script's link follows the variable", other.albedo_color.is_equal_approx(accent), str(other.albedo_color))
	await _show(mesh)
	# The material is a section of the node's inspector (an inspector inside it) once the resource's own button is clicked.
	for row in _find_all(EditorInterface.get_inspector(), "EditorPropertyResource", []):
		if str(row.get_edited_property()) == "material_override":
			var buttons := _find_all(row, "Button", [])
			if not buttons.is_empty():
				await _click(buttons[0])
	await _frames(20)
	for inspector: EditorInspector in _find_all(EditorInterface.get_inspector(), "EditorInspector", []):
		inspector.expand_all_folding()
	await _frames(10)
	var through := _chip_for("albedo_color")
	_check("the sub-resource's own row, in the node's inspector, reads as linked", through != null and _row_of(through).is_read_only(), str(through))
	await _center("albedo_color")
	await _shot("12-script-link-through-node")
	await _pause()
	if through:
		var through_button := _button_for("albedo_color")
		await _click(through_button)
		var through_popup := _popup_of(through_button)
		var through_unlink: Button = null
		for b: Button in _find_all(through_popup, "Button", []):
			if b.text.begins_with("Unlink") and b.is_visible_in_tree():
				through_unlink = b
		_check("its list offers Unlink", through_unlink != null)
		if through_unlink:
			await _click(through_unlink)
		_check("Unlink acts on the node's link, not on a link the material never had", ThemeDB.get_property_link(mesh, "material_override:albedo_color").is_empty(), ThemeDB.get_property_link(mesh, "material_override:albedo_color"))
		_check("... and the colour stays", other.albedo_color.is_equal_approx(accent), str(other.albedo_color))

	await _write("res://theme.css", original_css)
	await _write("res://extra.css", original_extra, true)
	print("[SL-TEST] DONE %d" % failures)
	get_tree().quit(failures)
