@tool
extends EditorPlugin
## Drives the UI screen's Styles and Computed panes like a user (tests/html_pane_looks/run.sh): selects an element by clicking the
## preview, then looks at the declarations the cascade drops, the Computed pane's grouping, sorting and struck declarations.
## Prints "[PANE-TEST] ok|FAIL <what>" lines and "[PANE-TEST] DONE"; PANE_OUT=<dir> saves screenshots.

var out := OS.get_environment("PANE_OUT")
var failed := 0
var passed := 0
var shot_index := 0


func _enter_tree() -> void:
	if OS.get_environment("PANE_TEST") != "":
		_run.call_deferred()


func _wait(seconds: float) -> void:
	await get_tree().create_timer(seconds).timeout


func _frames(count := 3) -> void:
	for i in count:
		await get_tree().process_frame


func _check(cond: bool, what: String) -> void:
	if cond:
		passed += 1
		print("[PANE-TEST] ok ", what)
	else:
		failed += 1
		print("[PANE-TEST] FAIL ", what)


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
	return found


func _find(cls: String) -> Node:
	var found := _find_all(EditorInterface.get_base_control(), cls, [])
	return found[0] if not found.is_empty() else null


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


func _show_tab(title: String) -> void:
	for tabs in _find_all(_find("HtmlUIEditor"), "TabContainer", []):
		for i in tabs.get_tab_count():
			if tabs.get_tab_title(i) == title:
				tabs.current_tab = i
	await _wait(0.5)


func _checkbox(label: String) -> CheckBox:
	for c in _find_all(_find("HtmlUIEditor"), "CheckBox", []):
		if c.text == label and c.is_visible_in_tree():
			return c
	return null


func _tree_texts(tree: Tree) -> Array:
	var texts := []
	var item := tree.get_root().get_first_child() if tree.get_root() else null
	var stack := []
	while item != null:
		texts.append(item.get_text(0))
		var child := item.get_first_child()
		if child != null and not item.collapsed:
			stack.push_back(item.get_next())
			item = child
			continue
		item = item.get_next()
		while item == null and not stack.is_empty():
			item = stack.pop_back()
	return texts


func _run() -> void:
	await _wait(6.0)
	get_window().size = Vector2i(1600, 1000)
	EditorInterface.set_main_screen_editor("UI")
	var doc = load("res://page.html")
	print("[PANE-TEST] loaded: ", doc)
	EditorInterface.edit_resource(doc)
	await _wait(2.5)
	await _scenario()
	print("[PANE-TEST] passed ", passed, " failed ", failed)
	print("[PANE-TEST] DONE")
	await _wait(1.0)
	get_tree().quit(1 if failed > 0 else 0)


func _scenario() -> void:
	var views := _find_all(EditorInterface.get_base_control(), "HtmlView", [])
	var st: Dictionary = _find("HtmlUIEditor").get_preview_state()
	print("[PANE-TEST] state: ", st.get("role"), " ", st.get("page_path"), " ", str(st.get("code_text")).substr(0, 60).replace("\n", " "))
	var view: Control = views[0] if not views.is_empty() else null
	for v in views:
		if v.query_selector("#hero") != null:
			view = v
	var element = view.query_selector("#hero") if view != null else null
	_check(element != null, "the preview shows #hero")
	var rect: Rect2 = element.get_bounding_rect()
	await _click_at(view.get_global_transform() * rect.get_center())
	await _wait(0.6)
	# Styles: the declarations the cascade drops are marked.
	await _show_tab("Styles")
	await _wait(0.5)
	var marks := _find_all(_find("HtmlUIEditor"), "TextureRect", []).filter(func(n): return n.name == "InvalidMark")
	_check(marks.size() == 4, "four declarations carry the warning mark (%d): colour, width: banana, opcity, margin: oops" % marks.size())
	await _shot("styles_invalid")
	# Computed: grouped, sorted, overridden declarations struck.
	await _show_tab("Computed")
	var pane := _find("HtmlUIComputedPane")
	var tree: Tree = _find_all(pane, "Tree", [])[0]
	var plain := _tree_texts(tree)
	_check(plain.has("margin-top") and plain.has("color"), "Computed lists margin-top and color (%d rows)" % plain.size())
	var group := _checkbox("Group")
	_check(group != null, "there is a Group box")
	if group != null:
		group.button_pressed = true
		await _wait(0.5)
		var grouped := _tree_texts(tree)
		_check(grouped.has("Layout") and grouped.has("Text") and grouped.has("Appearance"), "grouped: the Layout, Text and Appearance headings")
		_check(grouped.find("Layout") < grouped.find("margin-top") and grouped.find("margin-top") < grouped.find("Text"), "margin-top is under Layout")
	await _shot("computed_grouped")
	# Open margin-top: the margin that loses is struck.
	var item := tree.get_root().get_first_child()
	var found: TreeItem = null
	var queue := [item]
	while not queue.is_empty() and found == null:
		var it: TreeItem = queue.pop_front()
		while it != null:
			if it.get_text(0) == "margin-top":
				found = it
				break
			if it.get_first_child() != null:
				queue.push_back(it.get_first_child())
			it = it.get_next()
	_check(found != null, "margin-top is in the tree")
	if found != null:
		found.collapsed = false
		await _wait(0.4)
		var struck := 0
		var child := found.get_first_child()
		while child != null:
			if child.get_custom_draw_callback(0).is_valid():
				struck += 1
			child = child.get_next()
		_check(struck >= 1, "a losing margin declaration is drawn struck (%d)" % struck)
		await _shot("computed_struck")
	await _forced_state(view)


func _force_menu() -> MenuButton:
	for b in _find_all(_find("HtmlUIEditor"), "MenuButton", []):
		if b.text == ":hov":
			return b
	return null


func _forced_state(view: Control) -> void:
	await _show_tab("Styles")
	var element = view.query_selector("#hero")
	# The pointer is on #hero from the click that selected it: move it away, so :hover is only what the menu holds.
	var motion := InputEventMouseMotion.new()
	motion.position = Vector2(30, 30)
	motion.global_position = Vector2(30, 30)
	Input.parse_input_event(motion)
	await _wait(1.6) # #hero has a 1s colour transition
	var before: String = element.get_computed_style("color")
	_check(before == "rgb(138, 59, 0)", "without the pointer #hero has its own colour (%s)" % before)
	var menu := _force_menu()
	_check(menu != null, "the Styles pane has the :hov menu")
	if menu == null:
		return
	menu.get_popup().id_pressed.emit(0) # :hover
	await _wait(1.6)
	var state: Dictionary = view.get_forced_state()
	_check(state.hover and not state.active and not state.focus, "the :hover item holds :hover on the page (%s)" % str(state))
	_check(element.get_computed_style("color") != before and element.get_computed_style("color") == "rgb(0, 170, 102)", "#hero is green while :hover is held (%s, was %s)" % [element.get_computed_style("color"), before])
	await _shot("forced_hover")
	# Selecting another element lets go.
	for t in _find_all(_find("HtmlUIEditor"), "Tree", []):
		var item: TreeItem = t.get_root().get_first_child() if t.get_root() else null
		if item != null and item.get_text(0) == "html":
			item.select(0)
			t.item_selected.emit()
	await _wait(1.6)
	state = view.get_forced_state()
	_check(not state.hover and element.get_computed_style("color") == before, "another selection lets go of the held state (%s)" % str(state))
