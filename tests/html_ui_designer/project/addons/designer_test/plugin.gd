@tool
extends EditorPlugin
## Drives the UI screen's visual page designer like a user (tests/html_ui_designer/run.sh): real mouse drags on the preview select,
## resize, pad, space, move, reorder, insert and align, and the files on disk say what each one wrote. Prints "[DESIGN-TEST] ok|FAIL
## <what>" lines and "[DESIGN-TEST] DONE"; DESIGN_OUT=<dir> saves screenshots.

var out := OS.get_environment("DESIGN_OUT")
var failed := 0
var passed := 0
var shot_index := 0
var _last_pointer := Vector2.ZERO
var _warp := false
var css_original := ""
var html_original := ""


func _enter_tree() -> void:
	if OS.get_environment("DESIGN_TEST") != "":
		_run.call_deferred()


func _wait(seconds: float) -> void:
	await get_tree().create_timer(seconds).timeout


func _frames(count := 3) -> void:
	for i in count:
		await get_tree().process_frame


func _check(cond: bool, what: String) -> void:
	if cond:
		passed += 1
		print("[DESIGN-TEST] ok ", what)
	else:
		failed += 1
		print("[DESIGN-TEST] FAIL ", what)


func _shot(label: String) -> void:
	if out == "":
		return
	await _frames(4)
	shot_index += 1
	get_viewport().get_texture().get_image().save_png("%s/%02d_%s.png" % [out, shot_index, label])


func _find_all(node: Node, cls: String, found: Array) -> Array:
	if node.get_class() == cls:
		found.push_back(node)
	for child in node.get_children(true):
		_find_all(child, cls, found)
	# The Source and Styles docks of the UI screen are in the bottom panel (task 733); what is in them is still the screen's.
	if node.get_class() == "HtmlUIEditor":
		_find_all(node.get_source_dock(), cls, found)
		_find_all(node.get_styles_dock(), cls, found)
	return found


func _find(cls: String) -> Node:
	var found := _find_all(EditorInterface.get_base_control(), cls, [])
	return found[0] if not found.is_empty() else null


func _editor() -> Node:
	return _find("HtmlUIEditor")


func _state() -> Dictionary:
	return _editor().get_designer_state()


func _css() -> String:
	return FileAccess.get_file_as_string("res://style.css")


func _html() -> String:
	return FileAccess.get_file_as_string("res://page.html")


func _view() -> Control:
	for v in _find_all(EditorInterface.get_base_control(), "HtmlView", []):
		if v.query_selector("#a") != null:
			return v
	return null


# The window position of the middle of an element, and of a point of its box.
func _center(id: String) -> Vector2:
	var view := _view()
	var rect: Rect2 = view.query_selector("#" + id).get_bounding_rect()
	return view.get_global_transform() * rect.get_center()


func _page_point(x: float, y: float) -> Vector2:
	return _view().get_global_transform() * Vector2(x, y)


func _rect(id: String) -> Rect2:
	var view := _view()
	var rect: Rect2 = view.query_selector("#" + id).get_bounding_rect()
	return Rect2(view.get_global_transform() * rect.position, rect.size * _state().get("scale", 1.0))


func _scale() -> float:
	return _state().get("scale", 1.0)


func _event_mods(e: InputEventWithModifiers, mods: Dictionary) -> void:
	e.ctrl_pressed = mods.get("ctrl", false)
	e.shift_pressed = mods.get("shift", false)
	e.alt_pressed = mods.get("alt", false)


func _motion(p: Vector2, held: bool, mods := {}) -> void:
	var m := InputEventMouseMotion.new()
	m.position = p
	m.global_position = p
	# Godot starts a drag and drop from the relative motion it adds up, so a motion says how far it moved.
	m.relative = p - _last_pointer
	m.screen_relative = m.relative
	_last_pointer = p
	# A drag and drop asks where the real pointer is each frame (the drop target is drawn there), so it goes along on the hidden display.
	if _warp:
		Input.warp_mouse(p)
	if held:
		m.button_mask = MOUSE_BUTTON_MASK_LEFT
	_event_mods(m, mods)
	Input.parse_input_event(m)
	await _frames(2)


func _button(p: Vector2, pressed: bool, mods := {}) -> void:
	var b := InputEventMouseButton.new()
	b.button_index = MOUSE_BUTTON_LEFT
	b.pressed = pressed
	b.position = p
	b.global_position = p
	if pressed:
		b.button_mask = MOUSE_BUTTON_MASK_LEFT
	_event_mods(b, mods)
	Input.parse_input_event(b)
	await _frames(2)


func _click(p: Vector2, mods := {}) -> void:
	await _motion(p, false, mods)
	await _wait(0.1)
	await _button(p, true, mods)
	await _button(p, false, mods)
	await _wait(0.4)


# Presses at a, moves to b in steps and leaves the button down.
func _drag_to(a: Vector2, b: Vector2, mods := {}, steps := 10) -> void:
	await _motion(a, false, mods)
	await _wait(0.15)
	await _button(a, true, mods)
	for i in steps:
		await _motion(a.lerp(b, float(i + 1) / steps), true, mods)
	await _wait(0.2)


func _release(p: Vector2, mods := {}) -> void:
	await _button(p, false, mods)
	await _wait(0.6)


func _drag(a: Vector2, b: Vector2, mods := {}, steps := 10) -> void:
	await _drag_to(a, b, mods, steps)
	await _release(b, mods)


func _key(code: Key, mods := {}) -> void:
	for pressed in [true, false]:
		var e := InputEventKey.new()
		e.keycode = code
		e.physical_keycode = code
		e.pressed = pressed
		_event_mods(e, mods)
		Input.parse_input_event(e)
		await _frames(2)
	await _wait(0.6)


# The window position of the middle of the index-th element a selector matches.
func _center_of(selector: String, index: int) -> Vector2:
	var view := _view()
	var found: Array = view.query_selector_all(selector)
	var rect: Rect2 = found[index].get_bounding_rect()
	return view.get_global_transform() * rect.get_center()


func _undo() -> void:
	var ur := get_undo_redo()
	var history := ur.get_object_history_id(_editor())
	ur.get_history_undo_redo(history).undo()
	await _wait(0.6)


func _redo() -> void:
	var ur := get_undo_redo()
	var history := ur.get_object_history_id(_editor())
	ur.get_history_undo_redo(history).redo()
	await _wait(0.6)


func _select(id: String) -> void:
	await _click(_center(id))


func _handle(name: String) -> Vector2:
	var r: Rect2 = _state().get("handles", {}).get(name, Rect2())
	return r.get_center()


func _button_named(text: String) -> Button:
	for b in _find_all(_editor(), "Button", []):
		if b.text == text and b.is_visible_in_tree():
			return b
	return null


func _run() -> void:
	await _wait(6.0)
	get_window().size = Vector2i(1600, 1000)
	EditorInterface.set_main_screen_editor("UI")
	EditorInterface.edit_resource(load("res://page.html"))
	await _wait(2.5)
	await _scenario()
	print("[DESIGN-TEST] passed ", passed, " failed ", failed)
	print("[DESIGN-TEST] DONE")
	await _wait(1.0)
	get_tree().quit(1 if failed > 0 else 0)


func _scenario() -> void:
	css_original = _css()
	html_original = _html()
	var toggle: Button = null
	for b in _find_all(_editor(), "Button", []):
		if b.name == "DesignTool":
			toggle = b
	_check(toggle != null, "the toolbar has a Design switch")
	# A preview of 640 x 480 at 100%, with the source out of the way: the drags are on whole pixels.
	_editor().show_source(false)
	_editor().show_styles(false)
	for i in 4:
		await get_tree().process_frame
	for sb in _find_all(_editor(), "SpinBox", []):
		if sb.value == 1280:
			sb.value = 640
		elif sb.value == 720:
			sb.value = 480
	await _wait(0.8)
	toggle.button_pressed = true
	await _wait(1.0)
	_check(_view() != null and _state().get("active", false), "design mode is on and the preview shows #a")
	await _shot("design_on")
	await _selection()
	await _resize()
	await _move()
	await _bands()
	await _gaps()
	await _align()
	await _reorder()
	await _group_resize()
	await _arrow_keys()
	await _alt_copy()
	await _insert()
	await _shot("end")


func _selection() -> void:
	await _select("a")
	_check(_state().selection_ids == ["a"], "a click selects the element (%s)" % str(_state().selection_ids))
	await _click(_center("b"), {"shift": true})
	_check(_state().selection_ids.size() == 2 and _state().selection_ids.has("a") and _state().selection_ids.has("b"), "Shift-click adds a second (%s)" % str(_state().selection_ids))
	await _shot("multi_select")
	await _click(_center("b"), {"shift": true})
	_check(_state().selection_ids == ["a"], "Shift-click on a selected one takes it out (%s)" % str(_state().selection_ids))
	await _click(_page_point(600, 400))
	_check(_state().selection_ids.is_empty(), "a click on nothing clears the selection (%s)" % str(_state().selection_ids))
	# A marquee round two of the stack's boxes picks those two and not the stack.
	var s2 := _rect("s2")
	var s3 := _rect("s3")
	var from := Vector2(s2.end.x + 60, s3.end.y + 8)
	var to := Vector2(s2.position.x - 4, s2.position.y - 3)
	await _drag_to(from, to, {}, 12)
	await _shot("marquee")
	await _release(to)
	var ids: Array = _state().selection_ids
	_check(ids.size() == 2 and ids.has("s2") and ids.has("s3"), "a marquee selects what it holds (%s)" % str(ids))
	await _click(_page_point(600, 400))


func _resize() -> void:
	await _select("a")
	var s := _scale()
	var h := _handle("se")
	await _drag(h, h + Vector2(30, 20) * s, {"ctrl": true})
	var css := _css()
	_check(css.contains("width: 150px") and css.contains("height: 80px"), "dragging the corner writes width and height into the .abs rule")
	_check(css.replace("width: 150px", "width: 120px").replace("height: 80px", "height: 60px") == css_original, "nothing else in the sheet changed")
	_check(_html() == html_original, "the page is untouched")
	_check(String(_state().last_destination).contains(".abs in style.css"), "the tab says where it was written (%s)" % _state().last_destination)
	await _shot("resized")
	await _undo()
	_check(_css() == css_original, "undo puts the sheet back byte for byte")
	await _redo()
	_check(_css().contains("width: 150px"), "redo writes it again")
	await _undo()
	_check(_css() == css_original, "and undo again")
	# Shift keeps the proportions (2 : 1): the larger change wins.
	h = _handle("se")
	await _drag(h, h + Vector2(40, 4) * s, {"ctrl": true, "shift": true})
	_check(_css().contains("width: 160px") and _css().contains("height: 80px"), "Shift keeps the box 2 : 1 (%s)" % _css().substr(0, 0))
	await _undo()
	# Alt grows from the centre: the left and top follow.
	h = _handle("e")
	await _drag(h, h + Vector2(10, 0) * s, {"ctrl": true, "alt": true})
	_check(_css().contains("width: 140px") and _css().contains("left: 390px"), "Alt grows from the centre")
	await _undo()
	_check(_css() == css_original, "back to the original")


func _move() -> void:
	await _select("b")
	var s := _scale()
	var c := _center("b")
	await _drag(c, c + Vector2(-50, 30) * s, {"ctrl": true})
	var css := _css()
	_check(css.contains(".second { left: 470px; top: 130px;"), "dragging an absolute element writes left and top where they are declared (%s)" % css.get_slice("\n", 2))
	await _undo()
	_check(_css() == css_original, "undo")
	# Snapping to the left edge of #a: the drag stops 3 px short and the guide pulls it in.
	await _drag_to(c, c + Vector2(-117, 0) * s, {}, 14)
	_check(int(_state().guides) >= 1, "a snapped move draws a guide (%d)" % _state().guides)
	await _shot("snap_guide")
	await _release(c + Vector2(-117, 0) * s)
	_check(_css().contains(".second { left: 400px;"), "and lands on the line (%s)" % _css().get_slice("\n", 2))
	await _undo()
	_check(_css() == css_original, "undo")


func _bands() -> void:
	await _select("pad")
	var c := _center("pad")
	await _motion(c, false)
	await _wait(0.3)
	await _shot("padding_grips")
	var s := _scale()
	var g := _handle("padding_left")
	_check(g != Vector2.ZERO, "the padding grips show")
	await _drag(g, g + Vector2(8, 0) * s, {"ctrl": true})
	_check(_css().contains("padding-left: 18px"), "the left padding grip adds padding-left after the shorthand")
	await _undo()
	_check(_css() == css_original, "undo")
	await _select("row")
	await _motion(_center("row"), false)
	g = _handle("margin_top")
	await _drag(g, g + Vector2(0, -6) * s, {"ctrl": true})
	_check(_css().contains("margin-top: 14px"), "the margin grip writes margin-top")
	await _undo()
	await _select("pad")
	await _motion(c, false)
	g = _handle("padding_top")
	await _drag(g, g + Vector2(0, 6) * s, {"ctrl": true, "shift": true})
	_check(_css().contains("padding: 16px"), "Shift changes all four sides, as the shorthand")
	await _undo()
	_check(_css() == css_original, "undo")


func _gaps() -> void:
	await _select("row")
	await _motion(_center("row"), false)
	var gaps: Array = _state().gaps
	_check(gaps.size() == 2, "a flex container with three items shows two gap bars (%d)" % gaps.size())
	await _shot("gap_bars")
	if gaps.is_empty():
		return
	var g: Vector2 = (gaps[0] as Rect2).get_center()
	await _drag(g, g + Vector2(10, 0) * _scale(), {"ctrl": true})
	_check(_css().contains("column-gap: 22px"), "dragging a gap bar writes column-gap")
	await _shot("gap_dragged")
	await _undo()
	_check(_css() == css_original, "undo")


func _align() -> void:
	await _select("a")
	await _click(_center("b"), {"shift": true})
	var top := _button_named("Top")
	_check(top != null, "there is a Top button")
	if top == null:
		return
	top.pressed.emit()
	await _wait(0.8)
	_check(_css().contains(".second { left: 520px; top: 20px;"), "Top aligns the second one's top to the first's (%s)" % _css().get_slice("\n", 2))
	await _undo()
	_check(_css() == css_original, "undo")
	await _select("row")
	var cell: Button = null
	var cells: Array = []
	for b in _find_all(_editor(), "Button", []):
		if b.toggle_mode and b.is_visible_in_tree() and b.custom_minimum_size.x > 0 and b.custom_minimum_size.x <= 40:
			cells.push_back(b)
	_check(cells.size() == 9, "the 3 x 3 alignment grid has nine cells (%d)" % cells.size())
	if cells.size() == 9:
		cells[8].pressed.emit()
		await _wait(0.8)
		_check(_css().contains("justify-content: flex-end") and _css().contains("align-items: flex-end"), "the bottom right cell writes justify-content and align-items")
		await _undo()
		_check(_css() == css_original, "undo")
	await _click(_page_point(600, 400))


func _reorder() -> void:
	await _select("s1")
	var from := _center("s1")
	var s3 := _rect("s3")
	var to := Vector2(s3.get_center().x, s3.end.y - 2)
	await _drag_to(from, to, {}, 14)
	_check(bool(_state().drop_valid), "a drag in the flow shows where it would land")
	await _shot("reorder_indicator")
	await _release(to)
	var html := _html()
	_check(html.find("Two") < html.find("Three") and html.find("Three") < html.find("One"), "the first box is now last in the page's text")
	await _undo()
	_check(_html() == html_original, "undo restores the page byte for byte")
	# Alt copies.
	await _select("s1")
	await _drag(_center("s1"), to, {"alt": true})
	_check(_html().count("One") == 2, "Alt drops a copy (%d)" % _html().count("One"))
	await _undo()
	_check(_html() == html_original, "undo")


func _insert() -> void:
	var tree: Tree = null
	for t in _find_all(_editor(), "Tree", []):
		if t.is_visible_in_tree() and t.get_root() != null and t.get_root().get_first_child() != null and t.get_root().get_first_child().get_text(0) == "Elements":
			tree = t
	_check(tree != null, "the Design tab has the palette")
	if tree == null:
		return
	# The Design tab is in the bottom panel (task 733), a strip that scrolls: bring the palette into it.
	var holder: Node = tree.get_parent()
	while holder != null and not holder is ScrollContainer:
		holder = holder.get_parent()
	if holder != null:
		holder.ensure_control_visible(tree)
		await _frames(4)
	var item := tree.get_root().get_first_child().get_first_child()
	_check(item != null and item.get_text(0) == "div", "its first element is a div")
	var rect := tree.get_item_area_rect(item)
	var from := tree.get_global_transform() * rect.get_center()
	var to := _center("empty")
	_warp = true
	await _drag_to(from, to, {}, 16)
	_check(bool(_state().drop_valid), "dragging a palette item over the page shows a drop target")
	await _shot("insert_indicator")
	await _release(to)
	_warp = false
	var html := _html()
	var re := RegEx.create_from_string("<div id=\"empty\">\\s*<div></div>\\s*</div>")
	_check(re.search(html) != null, "the div landed inside #empty")
	if re.search(html) == null:
		print("[DESIGN-TEST] page after the drop:\n", html)
	await _shot("inserted")
	await _undo()
	_check(_html() == html_original, "undo removes it")


func _group_resize() -> void:
	# Two absolute boxes (#a 120 x 60 at 400, 20 and #b 100 x 60 at 520, 100): the group's bounds are 220 x 140.
	await _select("a")
	await _click(_center("b"), {"shift": true})
	var s := _scale()
	var h := _handle("se")
	_check(h != Vector2.ZERO, "a selection of two shows the group's size handles")
	await _shot("group_handles")
	await _drag_to(h, h + Vector2(22, 14) * s, {"ctrl": true})
	await _shot("group_resizing")
	_check(String(_state().gesture_text).begins_with("2 elements"), "the chip names the group while it is dragged (%s)" % _state().gesture_text)
	await _release(h + Vector2(22, 14) * s, {"ctrl": true})
	# 220 x 140 grows by a tenth: sizes by a tenth, and #b's place measured from the group's top left by a tenth too.
	var want := css_original.replace(".abs { position: absolute; left: 400px; top: 20px; width: 120px; height: 60px;", ".abs { position: absolute; left: 400px; top: 20px; width: 132px; height: 66px;")
	want = want.replace(".second { left: 520px; top: 100px; width: 100px;", ".second { left: 532px; top: 108px; width: 110px;")
	_check(want != css_original and _css() == want, "the group resize writes each box's own size and offsets, nothing else (%s)" % _css().get_slice("\n", 2))
	_check(_html() == html_original, "the page is untouched")
	await _undo()
	_check(_css() == css_original, "one undo puts the sheet back byte for byte")
	await _redo()
	_check(_css() == want, "redo writes it again")
	await _undo()
	_check(_css() == css_original, "and undo again")
	await _click(_page_point(600, 400))
	# Two boxes in the flow: only the far edges resize them, and only their sizes are written (one shared rule, one value).
	await _select("s2")
	await _click(_center("s3"), {"shift": true})
	h = _handle("s")
	_check(h != Vector2.ZERO and _state().selection_count == 2, "two boxes in the flow show the group's handles")
	await _drag(h, h + Vector2(0, 32) * s, {"ctrl": true})
	_check(_css() == css_original.replace("#stack div { height: 30px;", "#stack div { height: 45px;"), "boxes in the flow get only a height, in the rule they share (%s)" % _css().get_slice("\n", 6))
	await _undo()
	_check(_css() == css_original, "undo")
	await _click(_page_point(600, 400))


func _arrow_keys() -> void:
	# Absolute: the arrow keys nudge by a pixel, Shift by ten.
	await _select("a")
	await _key(KEY_RIGHT)
	_check(_css().contains(".abs { position: absolute; left: 401px;"), "an arrow key nudges an absolute element by 1 px (%s)" % _css().get_slice("\n", 1))
	await _undo()
	await _key(KEY_DOWN, {"shift": true})
	_check(_css().contains("top: 30px;"), "Shift and an arrow key nudge it by 10 px")
	await _undo()
	_check(_css() == css_original, "undo")
	# In the flow (a column of blocks): up and down reorder, as in Figma's auto layout; the other keys do nothing.
	await _select("s1")
	await _key(KEY_DOWN)
	var html := _html()
	_check(html.find("Two") < html.find("One") and html.find("One") < html.find("Three"), "down moves a block after its next neighbour")
	_check(_state().selection_ids == ["s1"], "and the element stays selected (%s)" % str(_state().selection_ids))
	await _undo()
	_check(_html() == html_original, "undo restores the page byte for byte")
	await _select("s1") # An undo selects by place, so the one that is there now.
	await _key(KEY_RIGHT)
	_check(_html() == html_original, "a key across the layout's axis changes nothing")
	await _key(KEY_UP)
	_check(_html() == html_original, "the first has no earlier place")
	await _key(KEY_DOWN, {"shift": true})
	html = _html()
	_check(html.find("Two") < html.find("Three") and html.find("Three") < html.find("One"), "Shift and down send it to the last place")
	await _undo()
	_check(_html() == html_original, "undo")
	await _select("s1")
	await _key(KEY_UP, {"shift": true})
	_check(_html() == html_original, "the first one cannot go further up")
	# Two together move as a block past the neighbour.
	await _select("s1")
	await _click(_center("s2"), {"shift": true})
	await _key(KEY_DOWN)
	html = _html()
	_check(html.find("Three") < html.find("One") and html.find("One") < html.find("Two"), "two selected move together past the next one")
	await _undo()
	_check(_html() == html_original, "undo")
	await _click(_page_point(600, 400))
	# A flex row: left and right.
	await _click(_center_of(".cell", 0))
	await _key(KEY_RIGHT)
	html = _html()
	_check(html.find(">2<") < html.find(">1<") and html.find(">1<") < html.find(">3<"), "right moves a flex item after its neighbour")
	await _shot("flex_reordered")
	await _undo()
	_check(_html() == html_original, "undo")
	await _click(_center_of(".cell", 0))
	await _key(KEY_DOWN)
	_check(_html() == html_original, "up and down do nothing in a row")
	await _click(_page_point(600, 400))


func _alt_copy() -> void:
	await _select("b")
	var s := _scale()
	var c := _center("b")
	var to := c + Vector2(40, 30) * s
	await _drag_to(c, to, {"ctrl": true, "alt": true})
	_check(bool(_state().copy_move), "Alt while dragging shows the copy and leaves the original")
	await _shot("alt_copy_drag")
	await _release(to, {"ctrl": true, "alt": true})
	var html := _html()
	var copy := "<div id=\"b\" class=\"abs second\" style=\"left: 560px; top: 130px;\"></div>"
	_check(html.count("class=\"abs second\"") == 2 and html.contains(copy), "the copy has the new offsets in its own style attribute (%d)" % html.count("class=\"abs second\""))
	_check(html.replace("\n\t" + copy, "") == html_original, "and nothing else of the page changed")
	_check(_css() == css_original, "the sheet, which the original uses, is untouched")
	_check(_state().selection_count == 1, "the copy is what is selected (%d)" % _state().selection_count)
	await _shot("alt_copied")
	await _undo()
	_check(_html() == html_original, "one undo takes the copy away")
	await _redo()
	_check(_html().count("class=\"abs second\"") == 2, "redo brings it back")
	await _undo()
	_check(_html() == html_original and _css() == css_original, "and undo again")
	await _click(_page_point(600, 400))
