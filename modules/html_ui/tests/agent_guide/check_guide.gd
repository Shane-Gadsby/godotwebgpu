extends SceneTree
## Run by run.sh: the lists of the agent guide (guide.json, from extract.py) and its recipes, against the engine.

var errors := 0


func _initialize() -> void:
	_run.call_deferred()


func fail(p_message: String) -> void:
	errors += 1
	print("guide: ", p_message)


func _run() -> void:
	root.size = Vector2i(1280, 720)
	var guide: Dictionary = JSON.parse_string(FileAccess.get_file_as_string("res://guide.json"))
	for declaration: String in guide.supported:
		if not _accepts(declaration):
			fail("listed as working, but dropped: " + declaration)
	for declaration: String in guide.unsupported:
		if _accepts(declaration):
			fail("listed as not working, but accepted: " + declaration)
	for line: Array in guide.api:
		for i in range(1, line.size()):
			if not _has_member(line[0], line[i]):
				fail("no such member: %s.%s" % [line[0], line[i]])
	await _check_screens()
	_check_drag()
	_check_cascade()
	print("guide: %d error(s)" % errors)
	quit(1 if errors else 0)


func _accepts(p_declaration: String) -> bool:
	var view := HtmlView.new()
	root.add_child(view)
	view.load_html_string("<style>.x { %s }</style><div class=x></div>" % p_declaration)
	view.update_now()
	var accepted := view.get_css_warnings().is_empty()
	view.free()
	return accepted


func _has_member(p_class: String, p_name: String) -> bool:
	if ClassDB.class_has_method(p_class, p_name) or ClassDB.class_has_signal(p_class, p_name):
		return true
	return ClassDB.class_get_property_list(p_class).any(func(p: Dictionary) -> bool: return p.name == p_name)


func _check_screens() -> void:
	var demo: Control = load("res://ui/screens_demo.gd").new()
	root.add_child(demo)
	demo.size = root.size
	demo.open_shop()
	await process_frame
	await process_frame
	var shop: HtmlView = demo.stack.get_top()
	if demo.stack.get_depth() != 2 or shop.query_selector_all(".slot").size() != 2:
		fail("the screens recipe did not open the shop")
	shop.leave_now()
	await process_frame
	if demo.stack.get_depth() != 1:
		fail("the screens recipe did not pop the shop")
	# Escape and the pad's B both go back.
	for event: InputEvent in [_key(KEY_ESCAPE), _pad(JOY_BUTTON_B)]:
		demo.open_shop()
		await process_frame
		await process_frame
		root.push_input(event)
		var release: InputEvent = event.duplicate()
		release.set("pressed", false)
		root.push_input(release)
		await process_frame
		if demo.stack.get_depth() != 1:
			fail("back did not pop a screen: " + event.as_text())
			demo.stack.pop()
	demo.free()


func _key(p_key: Key) -> InputEvent:
	var event := InputEventKey.new()
	event.keycode = p_key
	event.physical_keycode = p_key
	event.pressed = true
	return event


func _pad(p_button: JoyButton) -> InputEvent:
	var event := InputEventJoypadButton.new()
	event.button_index = p_button
	event.pressed = true
	return event


func _check_drag() -> void:
	var view: HtmlView = load("res://ui/drag_demo.gd").new()
	root.add_child(view)
	view.size = Vector2(400, 400)
	HtmlUITester.create(view).drag("#from", "#to")
	if view.dropped != {"id": 7}:
		fail("the drag recipe dropped %s" % [view.dropped])
	view.free()


## Engine defaults, then HtmlView.stylesheets, then the page, then add_stylesheet_string().
func _check_cascade() -> void:
	var sheet := CssStyleSheet.new()
	sheet.source = "#a, #b { width: 1px }"
	var view := HtmlView.new()
	root.add_child(view)
	view.stylesheets = [sheet] as Array[CssStyleSheet]
	view.load_html_string("<style>#b, #c { width: 2px }</style><div id=a></div><div id=b></div><div id=c></div>")
	view.add_stylesheet_string("#c { width: 3px }")
	var widths := ["a", "b", "c"].map(func(id: String) -> String: return view.get_element_by_id(id).get_computed_style("width"))
	if widths != ["1px", "2px", "3px"]:
		fail("the cascade order is not the one in the guide: %s" % [widths])
	view.free()
