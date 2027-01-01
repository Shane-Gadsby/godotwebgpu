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
	# The Source and Styles docks of the UI screen are in the bottom panel (task 733); what is in them is still the screen's.
	if node.get_class() == "HtmlUIEditor":
		_find_all(node.get_source_dock(), cls, found)
		_find_all(node.get_styles_dock(), cls, found)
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


func _hide_dialogs(node: Node) -> void:
	if node is AcceptDialog and (node as AcceptDialog).visible:
		(node as AcceptDialog).hide()
	for child in node.get_children(true):
		_hide_dialogs(child)


func _dismiss_dialogs() -> void:
	# Editing a built-in resource of a scene that is not open makes the editor complain about its path: the look is of the UI screen.
	_hide_dialogs(get_tree().root)
	await _frames(2)


func _show_tab(title: String) -> void:
	_find("HtmlUIEditor").show_styles(true)
	for tabs in _find_all(_find("HtmlUIEditor").get_styles_dock(), "TabContainer", []):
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
	await _value_editors(view)
	await _layout_extras(view)
	await _inline_source()
	await _inline_sheet()
	await _quick_fix()
	await _quick_fix_linked()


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
	# The element tree is a dock below Scene (task 730): the screen knows it.
	for t in [_find("HtmlUIEditor").get_dom_tree()]:
		var item: TreeItem = t.get_root().get_first_child() if t.get_root() else null
		if item != null and item.get_text(0) == "html":
			item.select(0)
			t.item_selected.emit()
	await _wait(1.6)
	state = view.get_forced_state()
	_check(not state.hover and element.get_computed_style("color") == before, "another selection lets go of the held state (%s)" % str(state))


func _mouse_event(point: Vector2, pressed: bool, double := false) -> void:
	var button := InputEventMouseButton.new()
	button.button_index = MOUSE_BUTTON_LEFT
	button.pressed = pressed
	button.double_click = double
	button.position = point
	button.global_position = point
	if pressed:
		button.button_mask = MOUSE_BUTTON_MASK_LEFT
	Input.parse_input_event(button)


func _drag(from: Vector2, to: Vector2) -> void:
	var motion := InputEventMouseMotion.new()
	motion.position = from
	motion.global_position = from
	Input.parse_input_event(motion)
	await _frames(2)
	_mouse_event(from, true)
	await _frames(2)
	for i in range(1, 7):
		var step := InputEventMouseMotion.new()
		step.position = from.lerp(to, i / 6.0)
		step.global_position = step.position
		step.button_mask = MOUSE_BUTTON_MASK_LEFT
		Input.parse_input_event(step)
		await _frames(1)
	_mouse_event(to, false)
	await _frames(3)


# A control's rectangle in the main window: a popup is its own embedded window, so its controls' positions are its own.
func _main_rect(control: Control) -> Rect2:
	var rect := control.get_global_rect()
	var window := control.get_window()
	if window != null and window != get_tree().root:
		rect.position += Vector2(window.position)
	return rect


func _css() -> String:
	return FileAccess.get_file_as_string("res://style.css")


func _visible_nodes(root: Node, cls: String) -> Array:
	return _find_all(root, cls, []).filter(func(n): return n.is_visible_in_tree())


func _value_editors(view: Control) -> void:
	get_tree().root.gui_embed_subwindows = true # Popups lie in the main window, so the screenshots have them.
	await _show_tab("Styles")
	var fx = view.query_selector("#fx")
	_check(fx != null, "the preview shows #fx")
	await _click_at(view.get_global_transform() * fx.get_bounding_rect().get_center())
	await _wait(0.8)
	var scale := EditorInterface.get_editor_scale()
	var buttons := _find_all(_find("HtmlUIStylesPane"), "Button", []).filter(func(b): return str(b.name).begins_with("ValueEditor") and b.is_visible_in_tree())
	_check(buttons.size() == 4, "#fx has four value editor buttons: transform, box-shadow, transition, background (%d)" % buttons.size())
	if buttons.size() != 4:
		return
	await _shot("styles_value_buttons")
	var popup: Window = _find("HtmlUIValueEditorPopup")
	# Angle: a click on the dial's right side turns it to 90 degrees.
	buttons[0].pressed.emit()
	await _wait(0.6)
	popup = _find("HtmlUIValueEditorPopup")
	var dial: Control = _visible_nodes(popup, "HtmlUIAngleDial")[0]
	await _shot("editor_angle_before")
	var dial_rect := _main_rect(dial)
	var radius := minf(dial_rect.size.x, dial_rect.size.y) / 2.0 - 6.0 * scale
	await _click_at(dial_rect.get_center() + Vector2(radius * 0.8, 0))
	await _wait(0.5)
	_check(_css().contains("rotate(90deg)"), "the dial wrote rotate(90deg) (%s)" % _css().substr(_css().find("#fx"), 140).replace("\n", " "))
	await _shot("editor_angle_after")
	popup.hide()
	await _wait(0.4)
	# Shadow: the Y offset field.
	buttons = _find_all(_find("HtmlUIStylesPane"), "Button", []).filter(func(b): return str(b.name).begins_with("ValueEditor") and b.is_visible_in_tree())
	buttons[1].pressed.emit()
	await _wait(0.6)
	popup = _find("HtmlUIValueEditorPopup")
	var spins := _visible_nodes(popup, "SpinBox")
	_check(spins.size() == 4, "the shadow editor has x, y, blur and spread fields (%d)" % spins.size())
	await _shot("editor_shadow_before")
	if spins.size() == 4:
		spins[1].value = 12
		await _wait(0.5)
		_check(_css().contains("box-shadow: 0 12px 10px #0004"), "the Y field wrote the shadow (%s)" % _css().substr(_css().find("box-shadow"), 50))
		spins[2].value = 24
		await _wait(0.5)
		await _shot("editor_shadow_after")
	popup.hide()
	await _wait(0.4)
	# Easing: a handle of the curve is dragged.
	buttons = _find_all(_find("HtmlUIStylesPane"), "Button", []).filter(func(b): return str(b.name).begins_with("ValueEditor") and b.is_visible_in_tree())
	buttons[2].pressed.emit()
	await _wait(0.6)
	popup = _find("HtmlUIValueEditorPopup")
	var curve: Control = _visible_nodes(popup, "HtmlUIEasingCurve")[0]
	await _shot("editor_easing_before")
	var rect := _main_rect(curve)
	var margin := 24.0 * scale
	var plot := Rect2(rect.position + Vector2(margin, margin), rect.size - Vector2(margin, margin) * 2.0)
	var handle := Vector2(plot.position.x + 0.42 * plot.size.x, plot.position.y + (1.5 - 0.0) / 2.0 * plot.size.y)
	var target := Vector2(plot.position.x + 0.1 * plot.size.x, plot.position.y + (1.5 - 0.9) / 2.0 * plot.size.y)
	await _drag(handle, target)
	await _wait(0.5)
	_check(_css().contains("cubic-bezier("), "dragging a handle wrote a cubic-bezier (%s)" % _css().substr(_css().find("transition"), 80).replace("\n", " "))
	await _shot("editor_easing_after")
	popup.hide()
	await _wait(0.4)
	# Gradient: the first marker is dragged along the bar, and a stop is added by a double click.
	buttons = _find_all(_find("HtmlUIStylesPane"), "Button", []).filter(func(b): return str(b.name).begins_with("ValueEditor") and b.is_visible_in_tree())
	buttons[3].pressed.emit()
	await _wait(0.6)
	popup = _find("HtmlUIValueEditorPopup")
	var bar: Control = _visible_nodes(popup, "HtmlUIGradientBar")[0]
	await _shot("editor_gradient_before")
	rect = _main_rect(bar)
	var bar_left := rect.position.x + 12.0 * scale
	var bar_width := rect.size.x - 24.0 * scale
	var marker_y := rect.position.y + 4.0 * scale + 24.0 * scale + 8.0 * scale
	await _drag(Vector2(bar_left, marker_y), Vector2(bar_left + 0.3 * bar_width, marker_y))
	await _wait(0.5)
	_check(_css().contains("30%"), "dragging the first marker wrote its position (%s)" % _css().substr(_css().find("linear-gradient"), 80))
	var bar_y := rect.position.y + 4.0 * scale + 12.0 * scale
	var middle := Vector2(bar_left + 0.65 * bar_width, bar_y)
	_mouse_event(middle, true, true)
	await _frames(2)
	_mouse_event(middle, false)
	await _wait(0.5)
	_check(_css().substr(_css().find("linear-gradient"), 120).count("%") >= 2, "a double click added a stop (%s)" % _css().substr(_css().find("linear-gradient"), 120))
	await _shot("editor_gradient_after")
	popup.hide()
	await _wait(0.4)


func _layout_extras(view: Control) -> void:
	# A small stage, so the preview is shown at its own size and the overlay's numbers can be read.
	for spin in _visible_nodes(_find("HtmlUIEditor"), "SpinBox"):
		if spin.value == 1280.0:
			spin.value = 560
		elif spin.value == 720.0:
			spin.value = 260
	await _wait(0.8)
	await _show_tab("Layout")
	for id in ["gx", "rx", "fl"]:
		var box: CheckBox = null
		for c in _visible_nodes(_find("HtmlUILayoutPane"), "CheckBox"):
			if c.text.contains("#" + id):
				box = c
		_check(box != null, "the Layout pane lists #%s" % id)
		if box != null:
			box.button_pressed = true
	var tracks := _checkbox("Show track sizes")
	if tracks != null:
		tracks.button_pressed = true
	for option in _visible_nodes(_find("HtmlUILayoutPane"), "OptionButton"):
		option.select(0) # No line numbers: the track sizes are what this checks.
		option.item_selected.emit(0)
	await _wait(0.8)
	var state: Dictionary = _find("HtmlUIEditor").get_layout_state()
	var labels: Array = state.get("labels", [])
	print("[PANE-TEST] overlay labels: ", labels)
	var fr_label := false
	for l in labels:
		fr_label = fr_label or str(l).contains("1fr")
	_check(fr_label, "a track label says the fr the template wrote beside its size")
	_check(state.get("flexes", []).size() == 1 and state.get("grids", []).size() == 2, "two grid overlays and a flex overlay are on")
	await _shot("layout_overlays")
	for id in ["gx", "rx", "fl"]:
		for c in _visible_nodes(_find("HtmlUILayoutPane"), "CheckBox"):
			if c.text.contains("#" + id):
				c.button_pressed = false
	await _wait(0.5)
	# A box model layer under the pointer is the one the page highlights.
	var hero = view.query_selector("#fx")
	await _click_at(view.get_global_transform() * hero.get_bounding_rect().get_center())
	await _wait(0.6)
	var box_rect: Rect2 = _find("HtmlUIEditor").get_layout_state().get("box_model_rect", Rect2())
	var motion := InputEventMouseMotion.new()
	motion.position = box_rect.position + Vector2(12, 12)
	motion.global_position = motion.position
	Input.parse_input_event(motion)
	await _wait(0.5)
	await _shot("layer_hover_margin")
	motion.position = box_rect.get_center()
	motion.global_position = motion.position
	Input.parse_input_event(motion)
	await _wait(0.5)
	await _shot("layer_hover_content")


func _inline_source() -> void:
	# A built-in HtmlDocument (a scene's inline source) opens in the UI screen as a page.
	var inline_doc := HtmlDocument.new()
	inline_doc.source = "<!doctype html>\n<html><body><h1 style=\"color: #246\">Inline source</h1><p>Written back to the resource.</p></body></html>\n"
	inline_doc.resource_path = "res://menu_scene.tscn::HtmlDocument_ab12c"
	EditorInterface.edit_resource(inline_doc)
	await _wait(1.0)
	await _dismiss_dialogs()
	await _wait(0.5)
	var editor = _find("HtmlUIEditor")
	var code: CodeEdit = _source_edit(editor)
	_check(code.text.contains("Inline source"), "the Source view shows the resource's text")
	code.set_caret_line(1)
	code.set_caret_column(0)
	code.insert_text_at_caret("<!-- edited here -->")
	await _wait(2.0)
	_check(inline_doc.source.contains("<!-- edited here -->"), "typing is written back to the resource")
	await _shot("inline_source")


func _quick_fix() -> void:
	# The quick fix menu on a misspelt property in the Source view (task 376): `opcity` offers `opacity`, choosing it rewrites the line.
	# The menu is made from the problems found for exactly the text, so it must not depend on how far the background analysis is.
	var doc = load("res://page.html")
	EditorInterface.edit_resource(doc)
	EditorInterface.set_main_screen_editor("UI")
	await _wait(0.3)
	await _dismiss_dialogs()
	var editor = _find("HtmlUIEditor")
	var code: CodeEdit = _source_edit(editor)
	var line := -1
	for i in code.get_line_count():
		if code.get_line(i).contains("opcity"):
			line = i
	_check(line >= 0, "the page's Source view has the misspelt property")
	if line < 0:
		return
	code.grab_focus()
	code.set_caret_line(line)
	code.set_caret_column(code.get_line(line).find("opcity") + 2)
	var problems: Node = _problems_of(code)
	_check(problems != null, "the Source view has the problems feature")
	if problems == null:
		return
	var shown: bool = problems.show_quick_fixes()
	_check(shown, "the quick fix menu opens on a misspelt property")
	var menu: PopupMenu = null
	for c in problems.get_children(true):
		if c is PopupMenu:
			menu = c
	var fix_id := -1
	if menu != null:
		for i in menu.item_count:
			if menu.get_item_text(i).contains("opacity"):
				fix_id = menu.get_item_id(i)
	_check(fix_id >= 0, "the menu offers opacity")
	await _shot("quick_fix_menu")
	if fix_id >= 0:
		menu.id_pressed.emit(fix_id)
		await _wait(0.5)
		_check(code.get_line(line).contains("opacity: 0.5") and not code.get_line(line).contains("opcity"), "choosing it rewrites the property")


func _inline_sheet() -> void:
	# A built-in CssStyleSheet (a scene's inline sheet) opens in the UI screen as a style sheet and is applied to a page of the project
	# (task 376). The scene is opened first, as a user would, while the UI screen still holds the inline source of the step before:
	# opening a scene lets the UI screen go of that resource, which freed it under the inspector (task 389: the editor died within
	# a second). The inspector must then show nothing of it, and the editor must keep running.
	var root := Control.new()
	root.name = "Menu"
	var card := HtmlView.new()
	card.name = "Card"
	root.add_child(card)
	card.owner = root
	var sheet_made := CssStyleSheet.new()
	sheet_made.source = ".card { outline: 3px solid #c0392b; padding: 8px; }\n"
	card.stylesheets = [sheet_made]
	var packed := PackedScene.new()
	packed.pack(root)
	ResourceSaver.save(packed, "res://sheet_scene.tscn")
	root.free()
	EditorInterface.open_scene_from_path("res://sheet_scene.tscn")
	await _wait(2.0)
	var edited := EditorInterface.get_edited_scene_root()
	_check(edited != null and edited.name == "Menu", "the scene with the HtmlView is open and the editor still runs")
	var shown := EditorInterface.get_inspector().get_edited_object()
	_check(shown == null or not (shown is HtmlDocument), "the inspector no longer shows the freed inline source")
	var sheet: CssStyleSheet = edited.get_node("Card").stylesheets[0]
	_check(sheet.resource_path.contains("::"), "the scene's sheet is built in (%s)" % sheet.resource_path)
	EditorInterface.edit_resource(sheet)
	EditorInterface.set_main_screen_editor("UI")
	await _wait(1.0)
	await _dismiss_dialogs()
	await _wait(0.5)
	var editor = _find("HtmlUIEditor")
	var code: CodeEdit = _source_edit(editor)
	_check(code.text.contains("outline: 3px"), "the Source view shows the inline sheet's text")
	var state: Dictionary = editor.get_preview_state()
	_check(state.get("role") == "stylesheet" and str(state.get("code_path")).ends_with("inline.css"), "the UI screen shows it as the style sheet inline.css (%s)" % state.get("code_path"))
	_check(str(state.get("page_path")).ends_with(".html"), "the sheet is shown on a page of the project (%s)" % state.get("page_path"))
	var view: Control = null
	for v in _find_all(EditorInterface.get_base_control(), "HtmlView", []):
		if v.query_selector("#hero") != null and v.is_visible_in_tree():
			view = v
	_check(view != null, "the preview shows that page")
	await _shot("inline_sheet")
	code.set_caret_line(0)
	code.set_caret_column(code.get_line(0).length())
	code.insert_text_at_caret(" #hero { color: #2a9d8f; }")
	await _wait(2.0)
	_check(sheet.source.contains("#hero { color: #2a9d8f; }"), "typing is written back to the sheet resource")
	await _shot("inline_sheet_edited")
	EditorInterface.set_main_screen_editor("UI")



func _quick_fix_linked() -> void:
	# A fix that needs the project index (task 376): the page's misspelt class names no rule, so the menu offers the class of the linked
	# sheet and a new rule there. The index is made by a scan that may still be running, so the menu must not come up empty meanwhile.
	# The class names are put together here: a script that names a class counts as using it, which hides the problem.
	var misspelt := "quik" + "fx"
	var doc = load("res://quickfix.html")
	EditorInterface.edit_resource(doc)
	EditorInterface.set_main_screen_editor("UI")
	await _wait(0.3)
	var editor = _find("HtmlUIEditor")
	var code: CodeEdit = _source_edit(editor)
	var line := -1
	for i in code.get_line_count():
		if code.get_line(i).contains("class=\"" + misspelt + "\""):
			line = i
	_check(line >= 0, "the page's Source view has the misspelt class")
	if line < 0:
		return
	code.grab_focus()
	code.set_caret_line(line)
	code.set_caret_column(code.get_line(line).find(misspelt) + 1)
	var problems: Node = _problems_of(code)
	var shown: bool = problems.show_quick_fixes()
	_check(shown, "the quick fix menu opens on a misspelt class")
	var menu: PopupMenu = null
	for c in problems.get_children(true):
		if c is PopupMenu:
			menu = c
	var fix_id := -1
	if menu != null:
		for i in menu.item_count:
			if menu.get_item_text(i).contains("Create the rule '." + misspelt + "'") and menu.get_item_text(i).contains("quickfix.css"):
				fix_id = menu.get_item_id(i)
	_check(fix_id >= 0, "the menu offers to create the rule in the linked sheet")
	if fix_id >= 0:
		menu.id_pressed.emit(fix_id)
		await _wait(0.5)
		_check(FileAccess.get_file_as_string("res://quickfix.css").contains("." + misspelt), "choosing it writes the rule to quickfix.css")


# Source is a tab of the bottom panel (task 733): the tests that type in it show it first.
func _show_source_dock() -> void:
	var a: Array = _find_all(EditorInterface.get_base_control(), "HtmlUIEditor", [])
	if not a.is_empty():
		a[0].show_source(true)


# The problems of the code editor that shows (there is one per file, task 404).
func _problems_of(code: CodeEdit) -> Node:
	for c in code.get_children(true):
		if c.get_class() == "HtmlCodeProblems":
			return c
	return null


func _source_edit(editor: Node) -> CodeEdit:
	editor.show_source(true)
	# One code editor per file shown (task 404): the one that shows.
	for e in _find_all(editor.get_source_dock(), "CodeEdit", []):
		if e.is_visible_in_tree():
			return e
	return null
