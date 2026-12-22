@tool
extends EditorPlugin
# Clicks and drags the Scene dock's lock, visibility and group buttons the way a user does, then checks the nodes.
# Prints "[TOGGLE-TEST] <check> PASS|FAIL ..." per check, then quits with the number of failures.

const BUTTON_VISIBILITY := 1
const BUTTON_LOCK := 3
const BUTTON_GROUP := 4

var failures := 0
var tree: Tree


func _enter_tree() -> void:
	_run.call_deferred()


func _frames(count := 5) -> void:
	for i in count:
		await get_tree().process_frame


func _check(check_name: String, ok: bool, detail: Variant = "") -> void:
	print("[TOGGLE-TEST] %s %s %s" % [check_name, "PASS" if ok else "FAIL", detail])
	if not ok:
		failures += 1


func _shot(shot_name: String) -> void:
	var dir := OS.get_environment("TOGGLE_SHOTS")
	if dir.is_empty():
		return
	await _frames(20)
	get_tree().root.get_texture().get_image().save_png(dir.path_join(shot_name + ".png"))


func _push(event: InputEvent) -> void:
	get_tree().root.push_input(event)
	await _frames(2)


func _mouse(at: Vector2, pressed: bool) -> void:
	var event := InputEventMouseButton.new()
	event.button_index = MOUSE_BUTTON_LEFT
	event.pressed = pressed
	event.button_mask = MOUSE_BUTTON_MASK_LEFT if pressed else 0
	event.position = at
	event.global_position = at
	await _push(event)


func _move(at: Vector2, held: bool) -> void:
	Input.warp_mouse(at) # Tree reads the real pointer to confirm a button click.
	var event := InputEventMouseMotion.new()
	event.button_mask = MOUSE_BUTTON_MASK_LEFT if held else 0
	event.position = at
	event.global_position = at
	await _push(event)


func _item(node_name: String) -> TreeItem:
	for item: TreeItem in tree.get_root().get_children():
		if item.get_text(0) == node_name:
			return item
	return null


# Where the button with this id sits on the row, on screen; Vector2.INF when the row has none.
func _button_at(node_name: String, id: int) -> Vector2:
	var item := _item(node_name)
	if item == null:
		return Vector2.INF
	var index := item.get_button_by_id(0, id)
	if index == -1:
		return Vector2.INF
	var rect := tree.get_item_area_rect(item, 0, index)
	return tree.get_global_transform_with_canvas() * rect.get_center()


func _click_button(node_name: String, id: int) -> void:
	var at := _button_at(node_name, id)
	await _move(at, false)
	await _mouse(at, true)
	await _mouse(at, false)
	await _frames(5)


func _drag_button(from: String, to: String, id: int) -> void:
	var start := _button_at(from, id)
	var end := _button_at(to, id)
	await _move(start, false)
	await _mouse(start, true)
	for step in range(1, 9):
		await _move(start.lerp(end, step / 8.0), true)
	await _mouse(end, false)
	await _frames(5)


func _locked(root: Node, names: Array) -> Array:
	var out := []
	for node_name: String in names:
		out.append(root.get_node(node_name).has_meta("_edit_lock_"))
	return out


func _history() -> UndoRedo:
	var manager := get_undo_redo()
	return manager.get_history_undo_redo(manager.get_object_history_id(EditorInterface.get_edited_scene_root()))


func _run() -> void:
	await _frames(30)
	EditorInterface.open_scene_from_path("res://main.tscn")
	await _frames(30)
	var root := EditorInterface.get_edited_scene_root()
	for node: Node in EditorInterface.get_base_control().find_children("*", "Tree", true, false):
		if node.is_visible_in_tree() and node.get_root() and node.get_root().get_text(0) == "Root":
			tree = node
	_check("found the Scene dock's tree", tree != null)
	if tree == null:
		get_tree().quit(failures)
		return
	EditorInterface.get_selection().clear()
	await _frames(10)

	# An unlocked lockable node keeps an empty lock slot; a plain Node has none.
	var slot := _button_at("A", BUTTON_LOCK)
	_check("unlocked Node3D has a lock slot", slot != Vector2.INF)
	if slot != Vector2.INF:
		var item := _item("A")
		_check("the slot is empty", item.get_button_color(0, item.get_button_by_id(0, BUTTON_LOCK)).a == 0.0)
	_check("a plain Node has no lock slot", _button_at("Plain", BUTTON_LOCK) == Vector2.INF)
	await _shot("1_unlocked")

	# Control: a plain click on a visibility button.
	await _click_button("D", BUTTON_VISIBILITY)
	_check("control: click hides D", not root.get_node("D").visible)
	root.get_node("D").visible = true
	await _frames(5)

	# Clicking the empty slot locks; the icon shows; undo unlocks.
	var history := _history()
	var version := history.get_version()
	await _click_button("A", BUTTON_LOCK)
	_check("click the empty slot locks A", _locked(root, ["A", "B"]) == [true, false], _locked(root, ["A", "B"]))
	var a_item := _item("A")
	_check("A shows its lock icon", a_item.get_button_color(0, a_item.get_button_by_id(0, BUTTON_LOCK)).a == 1.0)
	_check("one action", history.get_version() == version + 1, history.get_version() - version)
	await _shot("2_clicked_a")
	history.undo()
	await _frames(5)
	_check("undo unlocks A", _locked(root, ["A"]) == [false])

	# Dragging from B's slot down to D locks B, C and D in one action.
	version = history.get_version()
	await _drag_button("B", "D", BUTTON_LOCK)
	_check("drag locks B to D", _locked(root, ["A", "B", "C", "D"]) == [false, true, true, true], _locked(root, ["A", "B", "C", "D"]))
	_check("drag is one action", history.get_version() == version + 1, history.get_version() - version)
	await _shot("3_dragged_b_to_d")
	history.undo()
	await _frames(5)
	_check("undo unlocks all three", _locked(root, ["B", "C", "D"]) == [false, false, false])
	history.redo()
	await _frames(5)
	_check("redo locks all three", _locked(root, ["B", "C", "D"]) == [true, true, true])

	# Dragging up from a locked row unlocks; rows already in that state are left alone.
	await _drag_button("D", "A", BUTTON_LOCK)
	_check("drag up from a locked row unlocks", _locked(root, ["A", "B", "C", "D"]) == [false, false, false, false], _locked(root, ["A", "B", "C", "D"]))

	# Visibility drags still work.
	await _drag_button("A", "C", BUTTON_VISIBILITY)
	var visible := [root.get_node("A").visible, root.get_node("B").visible, root.get_node("C").visible, root.get_node("D").visible]
	_check("visibility drag hides A to C", visible == [false, false, false, true], visible)
	history.undo()
	await _frames(5)
	_check("undo shows them again", root.get_node("B").visible)

	# Group buttons drag too (only grouped rows show one, so a drag ungroups).
	for node_name: String in ["A", "B", "C"]:
		root.get_node(node_name).set_meta("_edit_group_", true)
	EditorInterface.edit_node(root) # Rebuilds the rows.
	tree.get_parent().call("update_tree")
	await _frames(10)
	await _drag_button("A", "C", BUTTON_GROUP)
	var grouped := [root.get_node("A").has_meta("_edit_group_"), root.get_node("B").has_meta("_edit_group_"), root.get_node("C").has_meta("_edit_group_")]
	_check("group drag ungroups A to C", grouped == [false, false, false], grouped)

	get_tree().quit(failures)
