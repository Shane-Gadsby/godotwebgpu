@tool
extends EditorPlugin
# Drags the 2D editor's handles of shaped lights with pushed mouse events, as a user does.
# Prints "[GIZMO-TEST] <check> PASS|FAIL ..." per check, then quits with the number of failures.

var failures := 0
var view: Control
var window: Viewport
var slow := OS.get_environment("GIZMO_SLOW") != "" # For the video: slower drags, with a pause to look at the result.


func _enter_tree() -> void:
	_run.call_deferred()


func _frames(count := 5) -> void:
	for i in count:
		await get_tree().process_frame


func _check(check_name: String, ok: bool, detail: Variant = "") -> void:
	print("[GIZMO-TEST] %s %s %s" % [check_name, "PASS" if ok else "FAIL", detail])
	if not ok:
		failures += 1


func _shot(shot_name: String) -> void:
	var dir := OS.get_environment("GIZMO_SHOTS")
	if dir.is_empty():
		return
	await _frames(20)
	get_tree().root.get_texture().get_image().save_png(dir.path_join(shot_name + ".png"))


func _mouse(at: Vector2, button: MouseButton, pressed: bool, mask := 0) -> void:
	var event := InputEventMouseButton.new()
	event.button_index = button
	event.pressed = pressed
	event.button_mask = mask
	event.position = at
	event.global_position = at
	window.push_input(event)
	await _frames(2)


func _move(at: Vector2, mask := 0) -> void:
	var event := InputEventMouseMotion.new()
	event.button_mask = mask
	event.position = at
	event.global_position = at
	window.push_input(event)
	await _frames(2)


func _select(node: Node) -> void:
	EditorInterface.get_selection().clear()
	EditorInterface.get_selection().add_node(node)
	EditorInterface.edit_node(node)
	await _frames(10)


func _history() -> UndoRedo:
	var manager := get_undo_redo()
	return manager.get_history_undo_redo(manager.get_object_history_id(EditorInterface.get_edited_scene_root()))


# Where a point in a node's local space is on the editor's screen.
func _screen(node: Node2D, local: Vector2) -> Vector2:
	return view.get_global_transform() * (node.get_viewport().global_canvas_transform * node.get_global_transform() * local)


# Press on a handle at local point from, move in steps to local point to, release (or cancel with the right button).
func _drag(light: Node2D, from: Vector2, to: Vector2, cancel := false) -> void:
	var start := _screen(light, from)
	var end := _screen(light, to)
	await _move(start)
	if slow:
		await _frames(25)
	await _mouse(start, MOUSE_BUTTON_LEFT, true, MOUSE_BUTTON_MASK_LEFT)
	var steps := 36 if slow else 6
	for i in steps:
		await _move(start.lerp(end, (i + 1.0) / steps), MOUSE_BUTTON_MASK_LEFT)
	if cancel:
		await _mouse(end, MOUSE_BUTTON_RIGHT, true, MOUSE_BUTTON_MASK_LEFT | MOUSE_BUTTON_MASK_RIGHT)
		await _mouse(end, MOUSE_BUTTON_LEFT, false)
	else:
		await _mouse(end, MOUSE_BUTTON_LEFT, false)


# One drag, then one undo, redo and undo: the properties come back as they were, so the drag was one action.
func _drag_checks(label: String, light: Node2D, props: Array, from: Vector2, to: Vector2, expected: Dictionary) -> void:
	await _select(light)
	var before := {}
	for p: String in props:
		before[p] = light.get(p)
	await _drag(light, from, to)
	var ok := true
	var detail := {}
	for p: String in expected:
		var value = light.get(p)
		detail[p] = value
		if typeof(value) == TYPE_VECTOR2:
			ok = ok and value.distance_to(expected[p]) <= 1.5
		elif typeof(value) == TYPE_PACKED_VECTOR2_ARRAY:
			ok = ok and value == expected[p]
		else:
			ok = ok and absf(value - expected[p]) <= 0.6
	_check("%s: dragging the handle sets %s" % [label, ", ".join(expected.keys())], ok, detail)
	await _shot(label.to_lower().replace(" ", "_"))
	if slow:
		await _frames(30)
	var after := {}
	for p: String in props:
		after[p] = light.get(p)
	_history().undo()
	if slow:
		await _frames(20)
	var restored := true
	for p: String in props:
		restored = restored and light.get(p) == before[p]
	_check("%s: undo puts everything back" % label, restored, before)
	_history().redo()
	var redone := true
	for p: String in props:
		redone = redone and light.get(p) == after[p]
	_check("%s: redo does it again" % label, redone)
	_history().undo()


# The polygon's handles: a point, the middle of an edge (adds a point), a right click (removes one).
func _polygon_checks(root: Node) -> void:
	var polygon: PointLight2D = root.get_node("Polygon")
	var hexagon := polygon.polygon
	_check("the polygon light starts as a hexagon", polygon.shape == PointLight2D.SHAPE_POLYGON and hexagon.size() == 6)
	var moved := hexagon.duplicate()
	moved[0] = Vector2(100, 20)
	await _drag_checks("Polygon point", polygon, ["polygon"], hexagon[0], Vector2(100, 20), { "polygon": moved })
	var added := hexagon.duplicate()
	added.insert(1, Vector2(80, 60))
	await _drag_checks("Polygon new point", polygon, ["polygon"], (hexagon[0] + hexagon[1]) / 2, Vector2(80, 60), { "polygon": added })
	await _drag_checks("Polygon last edge", polygon, ["polygon"], (hexagon[5] + hexagon[0]) / 2, Vector2(70, -90), { "polygon": hexagon + PackedVector2Array([Vector2(70, -90)]) })

	# Right click on a point removes it, in one action that undo brings back.
	await _select(polygon)
	var history_count := _history().get_history_count()
	# (The count cannot say an action was added: the redo left by the drag checks above is dropped by it.)
	await _mouse(_screen(polygon, hexagon[3]), MOUSE_BUTTON_RIGHT, true, MOUSE_BUTTON_MASK_RIGHT)
	await _mouse(_screen(polygon, hexagon[3]), MOUSE_BUTTON_RIGHT, false)
	var without := hexagon.duplicate()
	without.remove_at(3)
	_check("a right click removes a polygon point", polygon.polygon == without, polygon.polygon.size())
	await _shot("polygon_point_removed")
	_history().undo()
	_check("undo brings the removed point back", polygon.polygon == hexagon)
	# A polygon never goes below three points by the gizmo.
	polygon.polygon = PackedVector2Array([Vector2(-50, 40), Vector2(50, 40), Vector2(0, -50)])
	await _frames(5)
	history_count = _history().get_history_count()
	await _mouse(_screen(polygon, Vector2(0, -50)), MOUSE_BUTTON_RIGHT, true, MOUSE_BUTTON_MASK_RIGHT)
	await _mouse(_screen(polygon, Vector2(0, -50)), MOUSE_BUTTON_RIGHT, false)
	_check("a triangle keeps its three points", polygon.polygon.size() == 3 and _history().get_history_count() == history_count)
	# A right click while dragging cancels, also for a point that was being added.
	polygon.polygon = hexagon
	await _frames(5)
	history_count = _history().get_history_count()
	await _drag(polygon, (hexagon[0] + hexagon[1]) / 2, Vector2(90, 70), true)
	_check("a right click cancels the drag of a new polygon point", polygon.polygon == hexagon and _history().get_history_count() == history_count, polygon.polygon.size())


func _run() -> void:
	await _frames(30)
	get_tree().root.gui_embed_subwindows = true
	EditorInterface.open_scene_from_path("res://main.tscn")
	EditorInterface.set_main_screen_editor("2D")
	await _frames(30)
	var base := EditorInterface.get_base_control()
	var root := EditorInterface.get_edited_scene_root()
	for node: Control in base.find_children("*", "CanvasItemEditorViewport", true, false):
		view = node
	window = base.get_viewport()
	var radial: PointLight2D = root.get_node("Radial")
	var spot: PointLight2D = root.get_node("Spot")
	var rect: PointLight2D = root.get_node("Rect")
	var line: PointLight2D = root.get_node("Line")
	var textured: PointLight2D = root.get_node("Textured")
	if OS.get_environment("GIZMO_ONLY") == "polygon": # The short video of the polygon light's handles.
		await _polygon_checks(root)
		print("[GIZMO-TEST] failures %d" % failures)
		get_tree().quit(failures)
		return
	_check("the scene has shaped lights", radial.shape == PointLight2D.SHAPE_RADIAL and line.shape == PointLight2D.SHAPE_LINE)

	await _drag_checks("Radial radius", radial, ["radius", "inner_radius"], Vector2(100, 0), Vector2(160, 0), { "radius": 160.0 })
	await _drag_checks("Radial inner radius", radial, ["inner_radius"], Vector2(-30, 0), Vector2(-50, 0), { "inner_radius": 50.0 })
	# Dragging the radius under the inner radius pulls the inner radius in with it.
	await _drag_checks("Radial radius below inner", radial, ["radius", "inner_radius"], Vector2(100, 0), Vector2(20, 0), { "radius": 20.0, "inner_radius": 20.0 })

	# The cone's edge handle sits at the radius along the cone's half angle (30 degrees).
	await _drag_checks("Spot cone angle", spot, ["cone_angle", "cone_inner_angle"], Vector2.from_angle(deg_to_rad(30)) * 120.0, Vector2.from_angle(deg_to_rad(45)) * 120.0, { "cone_angle": 90.0 })
	await _drag_checks("Spot radius", spot, ["radius"], Vector2(120, 0), Vector2(200, 0), { "radius": 200.0 })
	await _drag_checks("Spot inner cone", spot, ["cone_inner_angle"], Vector2.from_angle(deg_to_rad(-10)) * 72.0, Vector2.from_angle(deg_to_rad(-25)) * 72.0, { "cone_inner_angle": 50.0 })

	await _drag_checks("Rect width", rect, ["size", "corner_radius"], Vector2(60, 0), Vector2(100, 0), { "size": Vector2(200, 60) })
	await _drag_checks("Rect height", rect, ["size", "corner_radius"], Vector2(0, 30), Vector2(0, 50), { "size": Vector2(120, 100) })
	await _drag_checks("Rect corner", rect, ["size", "corner_radius"], Vector2(60, 30), Vector2(90, 40), { "size": Vector2(180, 80) })
	await _drag_checks("Rect falloff", rect, ["falloff_distance"], Vector2(-80, 0), Vector2(-110, 0), { "falloff_distance": 50.0 })

	await _drag_checks("Line length", line, ["length", "width"], Vector2(100, 0), Vector2(150, 0), { "length": 300.0 })
	await _drag_checks("Line width", line, ["length", "width"], Vector2(0, 20), Vector2(0, 35), { "width": 70.0 })

	await _polygon_checks(root)

	# A right click cancels a drag and records nothing.
	await _select(radial)
	var steps := _history().get_history_count()
	await _drag(radial, Vector2(100, 0), Vector2(170, 0), true)
	_check("a right click cancels the drag", radial.radius == 100.0 and _history().get_history_count() == steps, [radial.radius, _history().get_history_count() - steps])

	# A light with a texture has no handles: the same drag moves the selection box, never a property.
	await _select(textured)
	steps = _history().get_history_count()
	var texture_position := textured.position
	await _drag(textured, Vector2(50, 0), Vector2(90, 0))
	_check("a textured light has no handles", textured.shape == PointLight2D.SHAPE_TEXTURE and _history().get_history_count() == steps or textured.position != texture_position, textured.position)
	if textured.position != texture_position:
		_history().undo()

	print("[GIZMO-TEST] failures %d" % failures)
	get_tree().quit(failures)
