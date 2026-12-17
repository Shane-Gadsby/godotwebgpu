@tool
extends EditorPlugin
# Clicks the align popup and drags a box handle the way a user does, then checks the nodes.
# Prints "[LAYOUT-TEST] <check> PASS|FAIL ..." per check, then quits with the number of failures.

var failures := 0


func _enter_tree() -> void:
	_run.call_deferred()


func _frames(count := 5) -> void:
	for i in count:
		await get_tree().process_frame


func _check(check_name: String, ok: bool, detail: Variant = "") -> void:
	print("[LAYOUT-TEST] %s %s %s" % [check_name, "PASS" if ok else "FAIL", detail])
	if not ok:
		failures += 1


func _shot(shot_name: String) -> void:
	var dir := OS.get_environment("LAYOUT_SHOTS")
	if dir.is_empty():
		return
	await _frames(20)
	get_tree().root.get_texture().get_image().save_png(dir.path_join(shot_name + ".png"))


func _mouse(viewport: Viewport, at: Vector2, button: MouseButton, pressed: bool, mask := 0) -> void:
	var event := InputEventMouseButton.new()
	event.button_index = button
	event.pressed = pressed
	event.button_mask = mask
	event.position = at
	event.global_position = at
	viewport.push_input(event)
	await _frames(2)


func _move(viewport: Viewport, at: Vector2, mask := 0) -> void:
	var event := InputEventMouseMotion.new()
	event.button_mask = mask
	event.position = at
	event.global_position = at
	viewport.push_input(event)
	await _frames(2)


func _click(control: Control) -> void:
	# The popups are embedded, so the main window takes every event, as it does for a user.
	var viewport: Viewport = get_tree().root
	var at := control.get_screen_position() + control.size / 2
	await _move(viewport, at)
	await _mouse(viewport, at, MOUSE_BUTTON_LEFT, true, MOUSE_BUTTON_MASK_LEFT)
	await _mouse(viewport, at, MOUSE_BUTTON_LEFT, false)


func _button(from: Node, tooltip: String) -> Button:
	for node: Node in from.find_children("*", "Button", true, false):
		if node.tooltip_text.begins_with(tooltip) and node.is_visible_in_tree():
			return node
	return null


func _select(node: Node) -> void:
	EditorInterface.get_selection().clear()
	EditorInterface.get_selection().add_node(node)
	EditorInterface.edit_node(node)
	await _frames(10)


func _inspector_editor(property: String) -> EditorProperty:
	for node: EditorProperty in EditorInterface.get_inspector().find_children("*", "EditorProperty", true, false):
		if node.get_edited_property() == property:
			return node
	return null


func _history() -> UndoRedo:
	var manager := get_undo_redo()
	return manager.get_history_undo_redo(manager.get_object_history_id(EditorInterface.get_edited_scene_root()))


func _run() -> void:
	await _frames(30)
	get_tree().root.gui_embed_subwindows = true # Puts popups in the screenshots and lets pushed clicks hover them.
	EditorInterface.open_scene_from_path("res://main.tscn")
	EditorInterface.set_main_screen_editor("2D")
	await _frames(30)
	var base := EditorInterface.get_base_control()
	var root := EditorInterface.get_edited_scene_root()
	var sprite: Sprite2D = root.get_node("Sprite")
	var box: Node2D = root.get_node("Box")
	var child: Sprite2D = box.get_node("Child")

	const ALIGN := "Align the selected Node2D"
	EditorInterface.get_selection().clear()
	await _frames()
	_check("toolbar hidden without a Node2D", _button(base, ALIGN) == null)

	await _select(sprite)
	var align := _button(base, ALIGN)
	_check("toolbar shown for a Node2D", align != null)
	if align == null:
		get_tree().quit(failures)
		return

	for property: String in ["layout_width", "layout_height"]:
		var editor := _inspector_editor(property)
		_check("inspector shows " + property, editor != null, editor.label if editor else "")
	_check("a sprite has no origin in the inspector", _inspector_editor("layout_origin") == null)
	_check("a sprite at scale 1 has nothing to revert", not sprite.property_can_revert("layout_width") or sprite.property_get_revert("layout_width") == sprite.layout_width)
	await _shot("1_sprite_before")

	await _click(align)
	await _shot("2_popup_open")
	var popup: Node = align.get_child(0, true)
	var center := _button(popup, "Center")
	for node: Button in popup.find_children("*", "Button", true, false):
		if node.tooltip_text == "Center":
			center = node
	_check("popup opened", center != null and center.is_visible_in_tree())
	await _click(center)
	_check("sprite centered in the viewport", sprite.position.is_equal_approx(Vector2(400, 300)), sprite.position)
	await _click(_button(popup, "Right Edge"))
	_check("one axis only", sprite.position.is_equal_approx(Vector2(736, 300)), sprite.position)
	await _click(_button(popup, "Top Left"))
	_check("top left", sprite.position.is_equal_approx(Vector2(64, 32)), sprite.position)
	popup.hide()
	await _shot("3_sprite_top_left")
	_history().undo()
	_history().undo()
	_check("undo", sprite.position.is_equal_approx(Vector2(400, 300)), sprite.position)
	_history().redo()
	_check("redo", sprite.position.is_equal_approx(Vector2(736, 300)), sprite.position)

	# Width through the inspector's own path.
	var width := _inspector_editor("layout_width")
	width.emit_changed("layout_width", 256.0)
	await _frames()
	_check("inspector width scales the sprite", sprite.scale.is_equal_approx(Vector2(2, 1)), sprite.scale)
	_history().undo()
	_check("undo width", sprite.scale.is_equal_approx(Vector2.ONE), sprite.scale)

	await _select(child)
	await _click(align)
	await _click(_button(popup, "Bottom Right"))
	_check("child aligned in the box", child.position.is_equal_approx(Vector2(168, 144)), child.position)
	popup.hide()
	await _shot("4_child_in_box")

	# Controls under Node2D parents: the align button, and the anchor presets with a parent that is not a Control.
	var card: Control = box.get_node("Card")
	await _select(card)
	align = _button(base, ALIGN)
	_check("toolbar shown for a Control under a Node2D", align != null)
	if align:
		await _click(align)
		popup = align.get_child(0, true)
		await _click(_button(popup, "Top Right"))
		_check("Control aligned in the box", card.position.is_equal_approx(Vector2(160, 0)), card.position)
		popup.hide()
	await _select(box.get_node("Row/Item"))
	_check("toolbar hidden for a Control in a Container", _button(base, ALIGN) == null)

	var shape: Polygon2D = root.get_node("Shape")
	var fill: Control = shape.get_node("Fill")
	await _select(fill)
	var anchors := _button(base, "Presets for the anchor")
	_check("anchor presets shown under a Polygon2D", anchors != null)
	if anchors:
		await _click(anchors)
		var anchors_popup: Node = anchors.get_child(0, true)
		await _click(_button(anchors_popup, "Full Rect"))
		_check("the Control anchor popup has the aspect choice", anchors_popup.find_children("*", "OptionButton", true, false).size() == 1)
		anchors_popup.hide()
	_check("Full Rect covers the polygon", fill.get_rect().is_equal_approx(Rect2(20, 10, 160, 100)), fill.get_rect())
	shape.polygon = PackedVector2Array([Vector2(0, 0), Vector2(240, 0), Vector2(240, 60), Vector2(0, 60)])
	await _frames()
	_check("and follows a new polygon", fill.get_rect().is_equal_approx(Rect2(0, 0, 240, 60)), fill.get_rect())
	await _shot("5a_control_fills_polygon")

	# Drag the box's bottom right handle.
	await _select(box)
	_check("a box has an origin in the inspector", _inspector_editor("layout_origin") != null)
	await _shot("5_box_before_drag")
	var to_screen := box.get_viewport().global_canvas_transform * box.get_global_transform()
	var view: Control = null
	for node: Control in base.find_children("*", "CanvasItemEditorViewport", true, false):
		view = node
	var handle: Vector2 = view.get_global_transform() * (to_screen * Vector2(200, 160)) + Vector2(5, 5)
	var target: Vector2 = view.get_global_transform() * (to_screen * Vector2(260, 220)) + Vector2(5, 5)
	var window := base.get_viewport()
	await _move(window, handle)
	await _mouse(window, handle, MOUSE_BUTTON_LEFT, true, MOUSE_BUTTON_MASK_LEFT)
	for i in 6:
		await _move(window, handle.lerp(target, (i + 1) / 6.0), MOUSE_BUTTON_MASK_LEFT)
	await _mouse(window, target, MOUSE_BUTTON_LEFT, false)
	_check("dragging the handle resizes the box", box.layout_size.distance_to(Vector2(260, 220)) < 4.0, box.layout_size)
	_check("and leaves the scale and position", box.scale == Vector2.ONE and box.position.is_equal_approx(Vector2(450, 120)), [box.scale, box.position])
	await get_tree().create_timer(0.6).timeout # The inspector refreshes on a timer.
	_check("the inspector follows the drag", is_equal_approx(_inspector_editor("layout_width").find_children("*", "EditorSpinSlider", true, false)[0].value, box.layout_width))
	await _shot("6_box_resized")
	_history().undo()
	_check("undo the drag", box.layout_size.is_equal_approx(Vector2(200, 160)), box.layout_size)

	# Node2D anchors: the toolbar's preset popup, then the inspector's preset, each undone.
	await _select(sprite)
	const ANCHORS := "Anchor the selected Node2D"
	var node_anchors := _button(base, ANCHORS)
	_check("anchor presets shown for a Node2D", node_anchors != null)
	if node_anchors:
		var before_position := sprite.position
		await _click(node_anchors)
		var node_anchors_popup: Node = node_anchors.get_child(0, true)
		await _shot("7_node_anchors_popup")
		await _click(_button(node_anchors_popup, "Full Rect"))
		node_anchors_popup.hide()
		_check("Full Rect stretches the sprite over the viewport", sprite.layout_mode == Node2D.LAYOUT_MODE_ANCHORS and sprite.layout_size.is_equal_approx(Vector2(800, 600)) and sprite.position.is_equal_approx(Vector2(400, 300)), [sprite.layout_size, sprite.position])
		await _frames()
		_check("the inspector shows the anchors", _inspector_editor("layout_anchor_right") != null and _inspector_editor("layout_offset_left") != null)
		_check("and the preset", sprite.get("layout_anchors_preset") == Control.PRESET_FULL_RECT)
		await _shot("8_sprite_full_rect")

		# Keep the texture's ratio: Fit, picked in the same popup.
		await _click(node_anchors)
		var aspect_options := node_anchors_popup.find_children("*", "OptionButton", true, false)
		_check("the Node2D anchor popup has the aspect choice", aspect_options.size() == 1)
		if aspect_options.size() == 1:
			var aspect: OptionButton = aspect_options[0]
			_check("it shows Stretch", aspect.selected == CanvasItem.LAYOUT_ASPECT_STRETCH, aspect.selected)
			aspect.select(CanvasItem.LAYOUT_ASPECT_FIT)
			aspect.item_selected.emit(CanvasItem.LAYOUT_ASPECT_FIT)
			await _frames()
			await _shot("9_node_aspect_popup")
			node_anchors_popup.hide()
			_check("Fit keeps the sprite's ratio, centered", sprite.layout_aspect == CanvasItem.LAYOUT_ASPECT_FIT and sprite.scale.is_equal_approx(Vector2(6.25, 6.25)) and sprite.layout_size.is_equal_approx(Vector2(800, 400)) and sprite.position.is_equal_approx(Vector2(400, 300)), [sprite.scale, sprite.layout_size, sprite.position])
			_check("the inspector shows the ratio and alignment", _inspector_editor("layout_aspect_ratio") != null and _inspector_editor("layout_aspect_alignment") != null)
			await _shot("10_sprite_fit")
			_history().undo()
			await _frames()
			_check("undo Fit", sprite.layout_aspect == CanvasItem.LAYOUT_ASPECT_STRETCH and sprite.scale.is_equal_approx(Vector2(6.25, 9.375)), [sprite.layout_aspect, sprite.scale])
		_history().undo()
		await _frames()
		_check("undo the preset", sprite.layout_mode == Node2D.LAYOUT_MODE_POSITION and sprite.scale.is_equal_approx(Vector2.ONE) and sprite.position.is_equal_approx(before_position), [sprite.layout_mode, sprite.scale, sprite.position])
		_check("the anchors leave the inspector", _inspector_editor("layout_anchor_right") == null)

	await _select(box)
	_check("the toolbar shows the anchor presets for a box too", _button(base, ANCHORS) != null)
	var preset := _inspector_editor("layout_anchors_preset")
	_check("inspector shows the anchors preset", preset != null)
	if preset:
		preset.emit_changed("layout_anchors_preset", Control.PRESET_BOTTOM_RIGHT)
		await _frames()
		_check("inspector preset anchors the box", box.layout_mode == Node2D.LAYOUT_MODE_ANCHORS and box.position.is_equal_approx(Vector2(600, 440)), box.position)
		_history().undo()
		await _frames()
		_check("undo the inspector preset", box.layout_mode == Node2D.LAYOUT_MODE_POSITION and box.position.is_equal_approx(Vector2(450, 120)), box.position)

	print("[LAYOUT-TEST] DONE %d" % failures)
	get_tree().quit(failures)
