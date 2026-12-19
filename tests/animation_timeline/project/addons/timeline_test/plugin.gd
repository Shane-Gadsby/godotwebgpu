@tool
extends EditorPlugin
# Clicks the buttons of the animation timeline the way a user does, then checks the animation.
# Prints "[TIMELINE-TEST] <check> PASS|FAIL ..." per check, then quits with the number of failures.

var failures := 0


func _enter_tree() -> void:
	_run.call_deferred()


func _frames(count := 5) -> void:
	for i in count:
		await get_tree().process_frame


func _check(check_name: String, ok: bool, detail: Variant = "") -> void:
	print("[TIMELINE-TEST] %s %s %s" % [check_name, "PASS" if ok else "FAIL", detail])
	if not ok:
		failures += 1


func _shot(shot_name: String) -> void:
	var dir := OS.get_environment("TIMELINE_SHOTS")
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


func _hovered(at: Vector2) -> Control:
	await _move(get_tree().root, at)
	return get_tree().root.gui_get_hovered_control()


func _run() -> void:
	await get_tree().create_timer(2.0).timeout
	EditorInterface.open_scene_from_path("res://main.tscn")
	await _frames(20)
	var player := EditorInterface.get_edited_scene_root().get_node("Player") as AnimationPlayer
	EditorInterface.edit_node(player)
	await get_tree().create_timer(1.0).timeout
	var base := EditorInterface.get_base_control()
	var timeline := base.find_children("*", "AnimationTimelineEdit", true, false)[0] as Control
	var animation := player.get_animation("move")
	var loop := _button(timeline, "Animation Looping")
	for mode: Animation.LoopMode in [Animation.LOOP_LINEAR, Animation.LOOP_PINGPONG, Animation.LOOP_NONE]:
		await _click(loop)
		await _frames(5)
		_check("loop mode %d" % mode, animation.loop_mode == mode and loop.button_pressed == (mode != Animation.LOOP_NONE), animation.loop_mode)
		await _shot("loop_%d" % mode)
	var add := _button(timeline, "Select a new track")
	_check("add track", add != null and await _hovered(add.get_global_rect().get_center()) == add)
	var filter := timeline.find_children("*", "LineEdit", true, false).filter(func(e: LineEdit) -> bool: return e.placeholder_text == "Filter Tracks")[0] as Control
	_check("track filter", await _hovered(filter.get_global_rect().get_center()) == filter)
	var length := timeline.find_children("*", "EditorSpinSlider", true, false)[0] as Control
	var over := await _hovered(length.get_global_rect().get_center())
	_check("length", over == length or length.is_ancestor_of(over), over)
	over = await _hovered(timeline.get_global_rect().get_center())
	_check("markers on the ruler", over.get_class() == "AnimationMarkerEdit", over)
	print("[TIMELINE-TEST] ", "PASS" if failures == 0 else "FAIL")
	get_tree().quit(0 if failures == 0 else 1)
