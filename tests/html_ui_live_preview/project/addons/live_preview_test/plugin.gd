@tool
extends EditorPlugin
# Drives the UI screen like a user: opens a page, clicks the preview, moves the caret in the source, types into the source and
# into a style sheet, and measures the preview with the Styles pane open. Prints "[LP-TEST] <check> PASS|FAIL ..." per check
# and "[LP-TEST] DONE <failures>", then quits. LP_SHOTS=<dir> saves a screenshot per step, LP_SLOW=1 types slowly (for a video).

var failures := 0
var shot_index := 0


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
	print("[LP-TEST] %s %s %s" % [name, "PASS" if ok else "FAIL", detail])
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


func _shot(label: String) -> void:
	var dir := OS.get_environment("LP_SHOTS")
	if dir.is_empty():
		return
	await _frames(4)
	shot_index += 1
	get_viewport().get_texture().get_image().save_png("%s/%02d_%s.png" % [dir, shot_index, label])


# The window size the run starts with: LP_SIZE=1920x1080 for the video, 1600x1000 otherwise.
func _full_size() -> Vector2i:
	var parts := OS.get_environment("LP_SIZE").split("x")
	return Vector2i(int(parts[0]), int(parts[1])) if parts.size() == 2 else Vector2i(1600, 1000)


func _slow() -> bool:
	return OS.get_environment("LP_SLOW") == "1"


func _state() -> Dictionary:
	return _find("HtmlUIEditor").get_preview_state()


# A mouse click at a point of the window, through the same input path a real one takes.
func _click_at(point: Vector2) -> void:
	var motion := InputEventMouseMotion.new()
	motion.position = point
	motion.global_position = point
	Input.parse_input_event(motion)
	await _frames(3)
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


# The centre of an element of the preview, in window coordinates (corner: just inside its left edge, on its own padding).
func _element_point(selector: String, corner := false) -> Vector2:
	var view: Control = _find("HtmlView")
	var element = view.query_selector(selector)
	if element == null:
		return Vector2(-1, -1)
	var rect: Rect2 = element.get_bounding_rect()
	# The centre of a box with children lands on a child: the corner is the box's own padding.
	return view.get_global_transform() * (rect.position + Vector2(6, rect.size.y / 2.0) if corner else rect.get_center())


func _type(text: String) -> void:
	for ch in text:
		var key := InputEventKey.new()
		key.pressed = true
		key.unicode = ch.unicode_at(0)
		key.keycode = ch.unicode_at(0) as Key
		Input.parse_input_event(key)
		await _frames(1)
		if _slow():
			await _seconds(0.12)


func _caret_to(code: CodeEdit, needle: String, add := 0) -> void:
	code.deselect() # A selection left by a click would stay and be typed over.
	var lines := code.text.split("\n")
	for i in lines.size():
		var at := lines[i].find(needle)
		if at >= 0:
			code.set_caret_line(i, false)
			code.set_caret_column(at + add, false)
			return
	push_error("no line with " + needle)


func _text_of(selector: String) -> String:
	var view: Control = _find("HtmlView")
	var element = view.query_selector(selector)
	return "<none>" if element == null else element.text_content


func _run() -> void:
	await _seconds(4.0) # The window, the file system scan and the language index.
	get_window().size = _full_size()
	EditorInterface.set_main_screen_editor("UI")
	EditorInterface.edit_resource(load("res://page.html"))
	await _seconds(2.0)
	await _test_picking_both_ways()
	await _test_typing()
	await _test_layout()
	await _test_stylesheet()
	print("[LP-TEST] DONE %d" % failures)
	get_tree().quit(1 if failures else 0)


func _test_picking_both_ways() -> void:
	var s := _state()
	_check("opened: the page is in the source and the preview", s.role == "page" and s.code_text.contains("Inventory") and _text_of("#title") == "Inventory", s.page_path)
	await _shot("opened")

	# A click in the preview: the element is selected, its start tag is selected in the source, its rule's line is tinted.
	var point := _element_point("#footer")
	_check("preview element has a place", point.x > 0, str(point))
	await _click_at(point)
	await _seconds(0.3)
	s = _state()
	_check("click selects the element", s.selected_id == "footer", str(s.selected_id))
	_check("click selects its start tag in the source", s.selected_text == '<p id="footer">', s.selected_text)
	_check("click tints its rule's line", s.tinted_line >= 0 and s.code_text.split("\n")[s.tinted_line].begins_with("\t#footer"), str(s.tinted_line))
	await _shot("click_element")

	# A click on a card: its rule is in the linked style sheet, so the Styles pane's source shows it.
	var point_card := _element_point("#sword", true)
	await _click_at(point_card)
	await _seconds(0.3)
	s = _state()
	_check("click on a card selects it", s.selected_id == "sword", "%s %s at %s" % [s.selected_tag, s.selected_id, point_card])
	await _shot("click_card")

	# The caret in a rule outlines the elements it matches.
	var code := _code_edit()
	_caret_to(code, "color: #8a3b00", 4)
	await _seconds(0.4)
	s = _state()
	_check("caret in .note rule outlines its two elements", s.match_count == 2, str(s.match_count))
	await _shot("caret_rule")
	_caret_to(code, 'id="shield"', 3)
	await _seconds(0.4)
	s = _state()
	_check("caret in a tag selects that element", s.selected_id == "shield" and s.match_count == 0, "%s %d" % [s.selected_id, s.match_count])
	await _shot("caret_element")
	_caret_to(code, "margin-top: 12px", 3)
	await _seconds(0.4)
	_check("caret in #footer rule outlines one element", _state().match_count == 1, str(_state().match_count))


func _code_edit() -> CodeEdit:
	_show_source_dock()
	var edits := _find_all(EditorInterface.get_base_control(), "CodeEdit", [])
	for e in edits:
		if e.is_visible_in_tree() and e.text.contains("Inventory"):
			return e
	return null


func _test_typing() -> void:
	var code := _code_edit()
	code.grab_focus()
	_caret_to(code, "Sturdy.", 7)
	await _frames(3)
	var reloads_before: int = _state().reloads
	await _type(" Heavy and wide.")
	var typed_at := Time.get_ticks_msec()
	# The page follows within a moment of the last key, and the source kept the keyboard.
	var follows := false
	for i in 40:
		await _seconds(0.1)
		if _text_of("#shield .note").contains("Heavy and wide."):
			follows = true
			break
	_check("typing: the page follows the text", follows, "after %d ms" % (Time.get_ticks_msec() - typed_at))
	var s := _state()
	_check("typing: the source kept the focus", s.code_has_focus, "")
	_check("typing: one reload for the burst, no scan", s.reloads - reloads_before <= 2 and s.scans <= 2, "reloads +%d, scans %d" % [s.reloads - reloads_before, s.scans])
	await _shot("typed")
	# A new element typed in.
	_caret_to(code, '<p id="footer">', 0)
	await _type('<p id="fresh">New line</p>\n')
	follows = false
	for i in 40:
		await _seconds(0.1)
		if _text_of("#fresh") == "New line":
			follows = true
			break
	_check("typing: a new element appears", follows)
	_check("typing: the source kept the focus after a new element", _state().code_has_focus)
	await _shot("typed_element")


func _test_layout() -> void:
	# Source and the cascade are tabs of the bottom panel (task 733): the page is the whole screen at every window size, with Source open under it.
	_show_source_dock()
	# The Source view follows the text editor's word wrap setting (task 404): with it on, a narrow window has no sideways scroll.
	EditorInterface.get_editor_settings().set_setting("text_editor/appearance/lines/word_wrap", 1)
	for size in [_full_size(), Vector2i(1366, 768), Vector2i(1280, 800), Vector2i(1024, 700)]:
		get_window().mode = Window.MODE_WINDOWED
		get_window().size = size
		await _seconds(0.8)
		var s := _state()
		var rect: Rect2 = s.preview_rect
		var screen: Rect2 = s.screen_rect
		var panels: Rect2 = s.panels_rect
		var window_size := get_window().size
		print("[LP-TEST] window %s screen %s preview %s source %s panels %s dom %s" % [window_size, screen, rect, s.source_rect, panels, s.dom_rect])
		_check("layout %dx%d: the screen fits the window" % [size.x, size.y], screen.end.x <= window_size.x + 1 and panels.end.x <= window_size.x + 1, "")
		var source: Rect2 = s.source_rect
		_check("layout %dx%d: the source is in the bottom panel, as wide as the window's centre (%d px)" % [size.x, size.y, source.size.x], s.source_shown and source.size.x >= screen.size.x - 12.0, "slot %s" % s.source_slot)
		_check("layout %dx%d: the page is the whole width of the screen" % [size.x, size.y], rect.size.x >= screen.size.x - 2.0, "page %s screen %s" % [rect, screen])
		_check("layout %dx%d: no sideways scroll in the source with word wrap on" % [size.x, size.y], not s.source_h_overflow and s.source_h_scroll == 0, "scroll %s overflow %s" % [s.source_h_scroll, s.source_h_overflow])
		_check("layout %dx%d: preview is %dx%d" % [size.x, size.y, rect.size.x, rect.size.y], rect.size.x >= 355 and rect.size.y >= 160, "source=%s dom=%s" % [s.source_shown, s.dom_shown])
		await _shot("layout_%d" % size.x)
	get_window().size = _full_size()
	await _seconds(0.8)


func _test_stylesheet() -> void:
	# A style sheet opens in the script editor, as any text file does; the UI screen takes it too and shows it on a page that links it.
	EditorInterface.edit_resource(load("res://style.css"))
	await _seconds(1.0)
	EditorInterface.set_main_screen_editor("UI")
	await _seconds(2.0)
	var s := _state()
	_check("style sheet: shown on a page that links it", s.role == "stylesheet" and s.page_path == "res://page.html", "%s on %s" % [s.role, s.page_path])
	await _shot("css_opened")
	await _click_at(_element_point("#shield", true))
	await _seconds(0.4)
	s = _state()
	_check("style sheet: a click selects the card's rule", s.selected_text == ".card", "'%s' on %s %s; %s" % [s.selected_text, s.selected_tag, s.selected_id, s.status])
	await _shot("css_click")
	var code := _code_edit_for("border-radius")
	_caret_to(code, "border-radius", 3)
	await _seconds(0.4)
	s = _state()
	_check("style sheet: the caret in .card outlines both cards", s.match_count == 2, str(s.match_count))
	await _shot("css_caret")
	# Edit the colour of the card heading: the page follows.
	code.grab_focus()
	_caret_to(code, "#9a2a2a", 1)
	var line := code.get_caret_line()
	code.select(line, code.get_caret_column(), line, code.get_caret_column() + 6)
	await _type("1f6f3f")
	var view: Control = _find("HtmlView")
	var follows := false
	for i in 40:
		await _seconds(0.1)
		var h3 = view.query_selector("#sword h3")
		if h3 != null and view.get_computed_style(h3, "color").contains("31, 111, 63"):
			follows = true
			break
	_check("style sheet: typing a colour restyles the page", follows)
	_check("style sheet: the source kept the focus", _state().code_has_focus)
	await _shot("css_typed")


func _code_edit_for(needle: String) -> CodeEdit:
	_show_source_dock()
	for e in _find_all(EditorInterface.get_base_control(), "CodeEdit", []):
		if e.is_visible_in_tree() and e.text.contains(needle):
			return e
	return null


# Source is a tab of the bottom panel (task 733): the tests that type in it show it first.
func _show_source_dock() -> void:
	var a: Array = _find_all(EditorInterface.get_base_control(), "HtmlUIEditor", [])
	if not a.is_empty():
		a[0].show_source(true)
