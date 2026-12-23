@tool
extends EditorPlugin
# Drives the UI screen's Layout pane like a user: opens a page, selects an element in the preview, opens the Layout tab, switches the grid
# and flex overlays on and off with their check boxes and settings, types values into the box model's fields and reads the Changes tab.
# Prints "[LAYOUT-TEST] <check> PASS|FAIL ..." per check and "[LAYOUT-TEST] DONE <failures>", then quits.
# LH_SHOTS=<dir> saves a screenshot per step, LH_SLOW=1 types slowly (for a video), LH_BREAK=<step> skips a step (grid-click, box-enter, styles-step).

var failures := 0
var shot_index := 0
var editor: Control


func _enter_tree() -> void:
	if "--import" in OS.get_cmdline_args():
		return
	_run.call_deferred()


func _frames(count := 3) -> void:
	for i in count:
		await get_tree().process_frame


func _seconds(s: float) -> void:
	await get_tree().create_timer(s).timeout


func _check(name: String, ok: bool, detail := "") -> void:
	print("[LAYOUT-TEST] %s %s %s" % [name, "PASS" if ok else "FAIL", detail])
	if not ok:
		failures += 1


func _find_all(node: Node, cls: String, out: Array) -> Array:
	if node.get_class() == cls:
		out.push_back(node)
	for child in node.get_children(true):
		_find_all(child, cls, out)
	# The Source and Styles docks of the UI screen are in the bottom panel (task 733); what is in them is still the screen's.
	if node.get_class() == "HtmlUIEditor":
		_find_all(node.get_source_dock(), cls, out)
		_find_all(node.get_styles_dock(), cls, out)
	return out


func _find(cls: String) -> Node:
	var found := _find_all(EditorInterface.get_base_control(), cls, [])
	return found[0] if not found.is_empty() else null


func _find_in(root: Node, cls: String, text: String) -> Node:
	for n in _find_all(root, cls, []):
		if n.text == text:
			return n
	return null


func _shot(label: String) -> void:
	var dir := OS.get_environment("LH_SHOTS")
	if dir.is_empty():
		return
	await _frames(4)
	shot_index += 1
	get_viewport().get_texture().get_image().save_png("%s/%02d_%s.png" % [dir, shot_index, label])


func _full_size() -> Vector2i:
	var parts := OS.get_environment("LH_SIZE").split("x")
	return Vector2i(int(parts[0]), int(parts[1])) if parts.size() == 2 else Vector2i(1600, 1000)


func _slow() -> bool:
	return OS.get_environment("LH_SLOW") == "1"


func _state() -> Dictionary:
	return editor.get_layout_state()


func _mouse_to(point: Vector2) -> void:
	var motion := InputEventMouseMotion.new()
	motion.position = point
	motion.global_position = point
	Input.parse_input_event(motion)
	await _frames(3)
	if _slow():
		await _seconds(0.25)


# A mouse click at a point of the window, through the same input path a real one takes.
func _click_at(point: Vector2) -> void:
	await _mouse_to(point)
	for pressed in [true, false]:
		var button := InputEventMouseButton.new()
		button.button_index = MOUSE_BUTTON_LEFT
		button.pressed = pressed
		button.position = point
		button.global_position = point
		if pressed:
			button.button_mask = MOUSE_BUTTON_MASK_LEFT
		Input.parse_input_event(button)
		await _frames(2)
	if _slow():
		await _seconds(0.3)


func _click_control(control: Control) -> void:
	await _scroll_to(control)
	await _click_at(control.get_global_rect().get_center())


# The box model is the top of the Layout tab: a user scrolls back up to it.
func _scroll_cascade_to_top() -> void:
	for sc in editor.get_tabs().find_children("*", "ScrollContainer", true, false):
		sc.scroll_vertical = 0
	await _frames(4)


# The cascade is in the bottom panel (task 733), a strip that scrolls: bring a control into it, as a user would.
func _scroll_to(control: Control) -> void:
	var holder: Node = control.get_parent()
	while holder != null and not holder is ScrollContainer:
		holder = holder.get_parent()
	if holder != null:
		holder.ensure_control_visible(control)
		await _frames(4)


func _element_point(selector: String, corner := false) -> Vector2:
	var view: Control = _find("HtmlView")
	var element = view.query_selector(selector)
	if element == null:
		return Vector2(-1, -1)
	var rect: Rect2 = element.get_bounding_rect()
	return view.get_global_transform() * (rect.position + Vector2(6, rect.size.y / 2.0) if corner else rect.get_center())


func _key(keycode: Key, unicode := 0, pressed := true) -> void:
	var key := InputEventKey.new()
	key.pressed = pressed
	key.keycode = keycode
	key.unicode = unicode
	Input.parse_input_event(key)
	await _frames(1)


func _type(text: String) -> void:
	for ch in text:
		await _key(ch.unicode_at(0) as Key, ch.unicode_at(0))
		if _slow():
			await _seconds(0.1)


func _enter() -> void:
	await _key(KEY_ENTER)
	await _key(KEY_ENTER, 0, false)
	await _frames(4)


func _escape() -> void:
	await _key(KEY_ESCAPE)
	await _key(KEY_ESCAPE, 0, false)
	await _frames(3)


# Types into a field of the box model as a user does: a click opens it, the text replaces what is there, Enter writes it.
func _edit_field(property: String, text: String, commit := true) -> void:
	await _scroll_cascade_to_top()
	var centers: Dictionary = _state()["field_centers"]
	if not centers.has(property):
		push_error("no field " + property)
		return
	await _click_at(centers[property])
	await _type(text)
	if commit and not _broken("box-enter"):
		await _enter()
	else:
		await _escape()
	await _seconds(0.3)


func _source() -> String:
	return _state()["source"]


func _tabs() -> TabContainer:
	# The cascade is the Styles dock of the bottom panel (task 733).
	editor.show_styles(true)
	_tall_bottom_panel()
	return editor.get_tabs()


# The bottom panel opens at a strip: the box model and the container rows are looked at in a taller one, as a user would drag it.
func _tall_bottom_panel() -> void:
	var node: Node = editor.get_styles_dock().get_parent()
	while node != null and not node is SplitContainer:
		node = node.get_parent()
	if node != null:
		node.split_offset = -460


func _show_tab(title: String) -> void:
	var tabs := _tabs()
	for i in tabs.get_tab_count():
		if tabs.get_tab_title(i) == title:
			tabs.current_tab = i
	await _frames(4)
	await _seconds(0.3)


func _count_label(text: String) -> int:
	var n := 0
	for l in _state()["labels"]:
		if l == text:
			n += 1
	return n


func _has_label(text: String) -> bool:
	return _count_label(text) > 0


func _has_label_containing(text: String) -> bool:
	for l in _state()["labels"]:
		if l.contains(text):
			return true
	return false


# A check that the run really measures something: LH_BREAK=<step> skips that step, and the checks after it must fail.
func _broken(step: String) -> bool:
	return OS.get_environment("LH_BREAK") == step


func _pixel(point: Vector2) -> Color:
	return get_viewport().get_texture().get_image().get_pixelv(point)


func _run() -> void:
	await _seconds(4.0) # The window, the file system scan and the language index.
	get_window().size = _full_size()
	EditorInterface.set_main_screen_editor("UI")
	EditorInterface.edit_resource(load("res://page.html"))
	await _seconds(2.0)
	editor = _find("HtmlUIEditor")
	# A device the size of the page, so the preview is not shrunk to fit.
	var spins := _find_all(editor, "SpinBox", [])
	if spins.size() >= 2:
		spins[0].value = 760
		spins[1].value = 760
	if OS.get_environment("LH_SHOW_SOURCE") == "1":
		editor.show_source(true)
	else:
		editor.show_source(false) # The page is what is looked at: it gets the room.
	await _seconds(1.0)
	await _test_containers()
	await _test_grid_overlay()
	await _test_flex_overlay()
	await _test_box_model()
	await _test_styles_tab()
	await _test_changes()
	print("[LAYOUT-TEST] DONE %d" % failures)
	get_tree().quit(1 if failures else 0)


func _test_containers() -> void:
	# Selected: the box at the bottom, so the containers' overlays are drawn on pages that are not highlighted.
	await _click_at(_element_point("#box", true))
	_check("select-box", _state()["selected_node"] > 0)
	await _show_tab("Layout")
	await _shot("layout-tab")
	var s := _state()
	_check("layout-tab-shown", s["layout_tab_shown"])
	var names := ""
	for c in s["containers"]:
		names += c + ";"
	_check("lists-grid", names.contains("div#g.grid off"), names)
	_check("lists-flex", names.contains("div#f.flex off") and names.contains("div#w.wrap off"), names)
	_check("no-plain-div", not names.contains("div#box"), names)
	_check("overlays-start-off", s["grids"].is_empty() and s["flexes"].is_empty())


func _test_grid_overlay() -> void:
	var view: Control = _find("HtmlView")
	var rect: Rect2 = view.query_selector("#g").get_bounding_rect()
	var probe: Vector2 = view.get_global_transform() * Vector2(rect.position.x + 3 + 12 + 120 + 7, rect.position.y + 3 + 12 + 25)
	await _shot("grid-off")
	var before := _pixel(probe)
	var check: CheckBox = _find_in(editor, "CheckBox", "div#g.grid")
	_check("grid-checkbox-found", check != null)
	if not _broken("grid-click"):
		await _click_control(check)
	await _seconds(0.3)
	await _shot("grid-on")
	var s := _state()
	_check("grid-overlay-on", s["grids"].size() == 1 and s["flexes"].is_empty(), str(s["grids"]))
	# The gap between the first two columns is hatched: that pixel is not the page's any more.
	var after := _pixel(probe)
	_check("grid-gap-hatched", _differs(before, after), "%s -> %s" % [before, after])
	_check("grid-line-numbers", _has_label("1") and _has_label("4") and _has_label("-1") and _has_label("-4"), str(s["labels"]))
	_check("grid-no-sizes-yet", not _has_label("120px"))
	# The settings: names, sizes, areas.
	var option: OptionButton = _find_all(editor, "OptionButton", []).filter(func(o): return o.item_count > 0 and o.get_item_text(0) == "Hide line labels")[0]
	option.select(2)
	option.item_selected.emit(2)
	await _frames(4)
	var tracks: CheckBox = _find_in(editor, "CheckBox", "Show track sizes")
	var areas: CheckBox = _find_in(editor, "CheckBox", "Show area names")
	await _click_control(tracks)
	await _click_control(areas)
	await _seconds(0.3)
	await _shot("grid-names-sizes-areas")
	s = _state()
	_check("grid-line-names", _has_label_containing("main-start") and _has_label_containing("full-start") and _has_label_containing("foot-end"), str(s["labels"]))
	_check("grid-track-sizes", _has_label("120px") and _has_label("80px") and _has_label("50px"), str(s["labels"]))
	_check("grid-area-names", _has_label("head") and _has_label("nav") and _has_label("side") and _has_label("foot"), str(s["labels"]))
	var extend: CheckBox = _find_in(editor, "CheckBox", "Extend grid lines")
	var far: Vector2 = view.get_global_transform() * Vector2(rect.position.x + 3 + 12 + 120, rect.end.y + 120)
	var before_extend := _pixel(far)
	await _click_control(extend)
	await _seconds(0.3)
	await _shot("grid-extended")
	_check("grid-extend-lines", _changed_near(far, before_extend), "%s -> %s" % [before_extend, _pixel(far)])
	# Back to numbers, then off.
	option.select(0)
	option.item_selected.emit(0)
	await _frames(4)
	_check("grid-labels-hidden", not _has_label("1") and not _has_label("-1") and not _has_label("main-start") and _has_label("120px"), str(_state()["labels"]))
	option.select(1)
	option.item_selected.emit(1)
	await _click_control(tracks)
	await _click_control(areas)
	await _click_control(extend)
	await _click_control(check)
	await _seconds(0.3)
	await _shot("grid-off-again")
	_check("grid-overlay-off", _state()["grids"].is_empty())
	_check("grid-pixel-restored", not _differs(before, _pixel(probe)), "%s -> %s" % [before, _pixel(probe)])


# Whether any pixel within a few of the point is not the colour it had before (a 1 px line lands between two pixels at a fraction).
func _changed_near(point: Vector2, before: Color, reach := 3) -> bool:
	var image := get_viewport().get_texture().get_image()
	for dx in range(-reach, reach + 1):
		for dy in range(-reach, reach + 1):
			if _differs(before, image.get_pixelv(point + Vector2(dx, dy))):
				return true
	return false


func _differs(a: Color, b: Color) -> bool:
	return absf(a.r - b.r) + absf(a.g - b.g) + absf(a.b - b.b) > 0.03


func _test_flex_overlay() -> void:
	var view: Control = _find("HtmlView")
	var rect: Rect2 = view.query_selector("#f").get_bounding_rect()
	# The dashed outline of the container sits on the content box's top edge: 2 + 10 in from the border box.
	var probe: Vector2 = view.get_global_transform() * Vector2(rect.position.x + 2 + 10 + 4, rect.position.y + 2 + 10)
	var before := _pixel(probe)
	var check: CheckBox = _find_in(editor, "CheckBox", "div#f.flex")
	await _click_control(check)
	var wrap: CheckBox = _find_in(editor, "CheckBox", "div#w.wrap")
	await _click_control(wrap)
	await _seconds(0.3)
	await _shot("flex-on")
	var s := _state()
	_check("flex-overlays-on", s["flexes"].size() == 2 and s["grids"].is_empty(), str(s["flexes"]))
	var found := false
	for dx in range(-3, 8):
		for dy in range(-2, 3):
			found = found or _differs(before, _pixel(probe + Vector2(dx, dy)))
	_check("flex-outline-drawn", found)
	await _click_control(check)
	await _click_control(wrap)
	await _seconds(0.3)
	await _shot("flex-off")
	_check("flex-overlays-off", _state()["flexes"].is_empty())
	# Select on the row: the element is selected, with its source.
	var select_buttons := _find_all(editor, "Button", []).filter(func(b): return b.text == "Select" and b.is_visible_in_tree())
	_check("select-buttons", select_buttons.size() == 3, str(select_buttons.size()))
	await _click_control(select_buttons[1])
	_check("select-from-row", _state()["selected_node"] > 0 and editor.get_preview_state()["selected_id"] == "f", str(editor.get_preview_state()["selected_id"]))


func _test_box_model() -> void:
	await _click_at(_element_point("#box", true))
	await _show_tab("Layout")
	await _shot("box-selected")
	var s := _state()
	_check("box-fields-show-used-values", "margin-top=12" in s["fields"] and "padding-left=14" in s["fields"] and "border-top-width=3" in s["fields"] and "width=200" in s["fields"] and "height=50" in s["fields"], str(s["fields"]))
	# Type a margin: it goes to the style attribute of the element, and the page and the field follow.
	await _edit_field("margin-top", "30")
	await _shot("box-margin-30")
	_check("box-edit-writes-file", _source().contains("margin-top: 30px"), _source().substr(_source().find("id=\"box\"") - 10, 80))
	await _seconds(0.5)
	_check("box-field-follows", "margin-top=30" in _state()["fields"], str(_state()["fields"]))
	var view: Control = _find("HtmlView")
	_check("page-follows", is_equal_approx(view.query_selector("#box").get_computed_style("margin-top").to_float(), 30.0))
	await _edit_field("width", "240")
	_check("box-width-written", _source().contains("width: 240px") and "width=240" in _state()["fields"])
	# A border width on a box that has a style.
	await _edit_field("border-left-width", "8")
	_check("box-border-written", _source().contains("border-left-width: 8px"))
	await _shot("box-border-8")
	# Escape puts the old number back; an error changes nothing and says so.
	var before := _source()
	await _edit_field("padding-top", "99", false)
	_check("box-escape-cancels", _source() == before and "padding-top=10" in _state()["fields"])
	await _edit_field("padding-top", "banana")
	_check("box-error-changes-nothing", _source() == before and "padding-top=10" in _state()["fields"])
	# A dash removes the declaration the field wrote.
	await _edit_field("margin-top", "-")
	_check("box-dash-removes", not _source().contains("margin-top: 30px") and "margin-top=12" in _state()["fields"], str(_state()["fields"]))
	await _shot("box-dash")


func _test_changes() -> void:
	await _show_tab("Changes")
	await _shot("changes")
	var changes: Array = _state()["changes"]
	var text := ""
	for c in changes:
		text += c + "\n"
	_check("changes-lists-edit", text.contains("width: 240px") and text.contains("border-left-width: 8px"), text)
	var revert: Button = _find_in(editor, "Button", "Revert all")
	_check("revert-found", revert != null and not revert.disabled)
	await _click_control(revert)
	await _seconds(0.5)
	await _shot("reverted")
	_check("revert-restores-file", not _source().contains("width: 240px") and not _source().contains("border-left-width"))
	_check("revert-clears-changes", _state()["changes"].is_empty())


func _label_with(text: String) -> Label:
	for l in _find_all(editor, "Label", []):
		if l.text == text and l.is_visible_in_tree():
			return l
	return null


func _focused_style_field() -> LineEdit:
	for l in _find_all(editor, "HtmlUIStyleField", []):
		if l.has_focus():
			return l
	return null


# What the Styles tab took over from the dev tools: how many elements a rule applies to, Copy, the arrow keys on a number, and what
# a declaration's tooltip says.
func _test_styles_tab() -> void:
	await _click_at(_element_point(".grid .m"))
	await _show_tab("Styles")
	await _seconds(0.3)
	await _shot("styles-tab")
	_check("styles-used-by", _label_with("5 elements") != null)
	var copy_buttons := _find_all(editor, "Button", []).filter(func(b): return b.tooltip_text.begins_with("Copy ") and b.is_visible_in_tree())
	_check("styles-copy-buttons", copy_buttons.size() >= 2, str(copy_buttons.size()))
	# The rule `.grid > div { padding: 6px }`: click the value, Up three times, Shift+Up once.
	var field: LineEdit = null
	for l in _find_all(editor, "HtmlUIStyleField", []):
		if l.is_visible_in_tree() and l.text == "6px":
			field = l
	_check("styles-padding-field", field != null)
	if field == null:
		return
	await _click_control(field)
	field.caret_column = 3
	for i in 0 if _broken("styles-step") else 3:
		await _key(KEY_UP)
		await _key(KEY_UP, 0, false)
		await _seconds(0.25)
	await _shot("styles-stepped")
	# The pane is rebuilt after every write: the field that has the focus now is the new one, with the caret in it.
	field = _focused_style_field()
	_check("styles-up-steps-and-writes", _source().contains("padding: 9px"), _source().substr(_source().find("padding: "), 40))
	_check("styles-field-keeps-focus", field != null and field.text == "9px", str(field.text if field != null else "no field"))
	var shift := InputEventKey.new()
	shift.pressed = true
	shift.keycode = KEY_UP
	shift.shift_pressed = true
	Input.parse_input_event(shift)
	await _seconds(0.4)
	_check("styles-shift-up-steps-10", _source().contains("padding: 19px"), _source().substr(_source().find("padding: "), 40))
	await _key(KEY_ESCAPE)
	await _seconds(0.3)
