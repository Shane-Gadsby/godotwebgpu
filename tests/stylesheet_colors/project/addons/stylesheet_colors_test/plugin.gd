@tool
extends EditorPlugin
# Opens the colour picker of an inspector Color property and of the UI screen's Styles pane in a windowed editor and picks
# stylesheet variables. Prints "[SC-TEST] <check> PASS|FAIL ..." per check and "[SC-TEST] DONE <failures>", then quits.
# SC_OUT (a folder) turns on screenshots, SC_SLOW=1 pauses between steps for a video.

var failures := 0
var out_dir := OS.get_environment("SC_OUT")
var slow := OS.get_environment("SC_SLOW") == "1"


func _enter_tree() -> void:
	if "--import" in OS.get_cmdline_args():
		return
	_run.call_deferred()


func _frames(count := 3) -> void:
	for i in count:
		await get_tree().process_frame


func _pause(seconds := 0.8) -> void:
	await _frames(3)
	if slow:
		await get_tree().create_timer(seconds).timeout


func _check(name: String, ok: bool, detail := "") -> void:
	print("[SC-TEST] %s %s %s" % [name, "PASS" if ok else "FAIL", detail])
	if not ok:
		failures += 1


func _find_all(node: Node, cls: String, out: Array) -> Array:
	if node.is_class(cls):
		out.push_back(node)
	for child in node.get_children(true):
		_find_all(child, cls, out)
	# The Source and Styles docks of the UI screen are in the bottom panel (task 733); what is in them is still the screen's.
	if node.get_class() == "HtmlUIEditor":
		_find_all(node.get_source_dock(), cls, out)
		_find_all(node.get_styles_dock(), cls, out)
	return out


func _shot(name: String) -> void:
	if out_dir.is_empty():
		return
	await _frames(4)
	OS.execute("import", ["-window", "root", "%s/%s.png" % [out_dir, name]])


# A real click on the (hidden) display's pointer: the control's centre in screen coordinates.
func _click(control: Control, button := MOUSE_BUTTON_LEFT) -> void:
	var at := control.get_screen_position() + control.size / 2.0
	OS.execute("xdotool", ["mousemove", "--sync", str(int(at.x)), str(int(at.y))])
	await _frames(3)
	OS.execute("xdotool", ["click", "1" if button == MOUSE_BUTTON_LEFT else "3"])
	await _frames(5)


func _button_with(root: Node, prefix: String) -> Button:
	for b: Button in _find_all(root, "Button", []):
		if b.text.begins_with(prefix) and b.is_visible_in_tree():
			return b
	return null


func _visible_swatches(picker: Node) -> Array:
	var out := []
	for s: Control in _find_all(picker, "ColorPresetButton", []):
		if s.is_visible_in_tree() and not (s as BaseButton).toggle_mode:
			out.push_back(s)
	return out


func _name_buttons(picker: Node) -> Array:
	var out := []
	for s: Control in _visible_swatches(picker):
		out.push_back(s.get_parent().get_child(1))
	return out


func _filter_for(picker: Node, text: String) -> void:
	for edit: LineEdit in _find_all(picker, "LineEdit", []):
		if edit.placeholder_text == "Filter":
			edit.text = text
			edit.text_changed.emit(text)
	await _frames(4)


func _name_button(picker: Node, name: String) -> Button:
	for b: Button in _name_buttons(picker):
		if b.text == name or b.text.begins_with(name):
			return b
	return null


func _run() -> void:
	await _frames(5)
	var fs := EditorInterface.get_resource_filesystem()
	while fs.is_scanning():
		await _frames(5)
	await _frames(30)
	# The UI screen first: opening a .css file in the script editor (the context menu action) caches it as a TextFile, which the
	# preview then cannot load as a style sheet.
	await _ui_screen_test()
	await _inspector_test()
	await _unsaved_test()
	print("[SC-TEST] DONE %d" % failures)
	get_tree().quit(failures)


func _inspector_test() -> void:
	EditorInterface.open_scene_from_path("res://main.tscn")
	await _frames(20)
	var root := EditorInterface.get_edited_scene_root()
	EditorInterface.edit_node(root)
	await _frames(10)
	var buttons := _find_all(EditorInterface.get_inspector(), "ColorPickerButton", [])
	_check("inspector has a colour property", not buttons.is_empty())
	if buttons.is_empty():
		return
	var button: ColorPickerButton = buttons[0]
	await _shot("00-inspector")
	await _pause()
	await _click(button)
	await _frames(10)
	var picker := button.get_picker()
	var popup := button.get_popup()
	_check("the picker opens", popup.visible)
	# The first scan reaches the picker a moment after the editor started.
	var header: Button = null
	for i in 100:
		header = _button_with(picker, "Stylesheet variables")
		if header:
			break
		await _frames(5)
	_check("the Stylesheet variables section is there", header != null)
	if header == null:
		return
	_check("it counts the colours (8 in theme.css and the @property default, 2 in page.html)", header.text == "Stylesheet variables (11)", header.text)
	# Unfolded in the UI screen's picker earlier: the state is shared.
	_check("it stays unfolded once the user opened it", header.button_pressed)
	await _pause()
	await _shot("01-inspector-picker-folded")
	header.button_pressed = true
	await _pause()
	await _shot("02-inspector-picker-open")
	_check("all colours listed once opened", _visible_swatches(picker).size() == 11, str(_visible_swatches(picker).size()))
	var names := []
	for b: Button in _name_buttons(picker):
		names.push_back(b.text)
	_check("a name declared twice shows its selector", names.has("--surface  (:root)") and names.has("--surface  (.dark)"), str(names))
	_check("a length is not listed", not names.has("--gap"))
	_check("an @property's initial-value is listed", names.has("--glow"), str(names))
	await _filter_for(picker, "glow")
	await _pause()
	await _shot("02b-inspector-picker-property-default")
	await _filter_for(picker, "")

	var filter: LineEdit = null
	for edit: LineEdit in _find_all(picker, "LineEdit", []):
		if edit.placeholder_text == "Filter":
			filter = edit
	_check("a filter field", filter != null)
	if filter:
		filter.text = "brand"
		filter.text_changed.emit("brand")
		await _pause()
		await _shot("03-inspector-picker-filtered")
		_check("filtering narrows the list", _visible_swatches(picker).size() == 2, str(_visible_swatches(picker).size()))
		filter.text = ""
		filter.text_changed.emit("")
		await _frames(3)

	await _filter_for(picker, "accent")
	var accent := _name_button(picker, "--accent")
	_check("--accent listed", accent != null)
	if accent:
		_check("its tooltip names value and place", accent.tooltip_text.contains("#ff8800") and accent.tooltip_text.contains("theme.css:5"), accent.tooltip_text)
		var at := accent.get_screen_position() + accent.size / 2.0
		OS.execute("xdotool", ["mousemove", "--sync", str(int(at.x)), str(int(at.y))])
		await get_tree().create_timer(1.6).timeout
		await _shot("04-inspector-picker-tooltip")
		await _pause()
		await _click(accent)
		await _frames(5)
		_check("picking sets the property", root.color.is_equal_approx(Color("#ff8800")), str(root.color))
		await _pause()
		await _shot("05-inspector-picker-picked")

	await _filter_for(picker, "brand-dark")
	var dark := _name_button(picker, "--brand-dark")
	_check("--brand-dark listed", dark != null)
	if dark:
		await _click(dark)
		await _frames(3)
		var expected := Color("#3366ff").lerp(Color.BLACK, 0.4)
		_check("a color-mix() variable is picked as the colour it computes", root.color.to_html(false) == expected.to_html(false), root.color.to_html(false) + " vs " + expected.to_html(false))

	await _filter_for(picker, "danger")
	var danger := _name_button(picker, "--danger")
	_check("--danger listed", danger != null)
	if danger:
		await _click(danger, MOUSE_BUTTON_RIGHT)
		await _frames(5)
		var found := false
		for menu: PopupMenu in _find_all(EditorInterface.get_base_control(), "PopupMenu", []):
			if menu.visible and menu.item_count == 1 and menu.get_item_text(0) == "Open File at Rule":
				found = true
				await _shot("06-inspector-picker-context-menu")
				menu.id_pressed.emit(0)
				menu.hide()
		_check("the context menu offers Open File at Rule", found)
		await _frames(20)
		var current := EditorInterface.get_script_editor().get_current_editor()
		var ok := false
		if current:
			var code := current.get_base_editor() as CodeEdit
			ok = code != null and code.get_caret_line() == 5 and code.text.contains("--danger")
			await _shot("07-opened-at-rule")
		_check("the file opens at the rule", ok)
	popup.hide()
	await _frames(5)


# A variable typed into theme.css in the script editor and not saved is in the picker: the code editor hands its text to the index.
func _unsaved_test() -> void:
	var current := EditorInterface.get_script_editor().get_current_editor()
	var code: CodeEdit = current.get_base_editor() as CodeEdit if current else null
	_check("theme.css is open in the script editor", code != null and code.text.contains("--danger"))
	if code == null:
		return
	code.set_caret_line(6)
	code.set_caret_column(0)
	code.insert_text_at_caret("\t--typed: #123456;\n")
	await _frames(40)
	# Whether the UI screen's live preview has saved the file by now varies with timing, so the file's state is only reported: the unit tests
	# ("an unsaved buffer's variables are listed at once...") hold the unsaved case.
	print("[SC-TEST] note: typed variable on disk: %s" % FileAccess.get_file_as_string("res://theme.css").contains("--typed"))
	var root := EditorInterface.get_edited_scene_root()
	EditorInterface.edit_node(root)
	await _frames(10)
	var buttons := _find_all(EditorInterface.get_inspector(), "ColorPickerButton", [])
	_check("inspector has a colour property again", not buttons.is_empty())
	if buttons.is_empty():
		return
	var button: ColorPickerButton = buttons[0]
	await _click(button)
	await _frames(10)
	var picker := button.get_picker()
	await _filter_for(picker, "typed")
	var typed := _name_button(picker, "--typed")
	_check("an unsaved variable is listed", typed != null)
	await _shot("13-unsaved-variable-listed")
	if typed:
		await _click(typed)
		await _frames(3)
		_check("and can be picked", root.color.is_equal_approx(Color("#123456")), str(root.color))
	button.get_popup().hide()
	await _frames(5)


func _find_item(item: TreeItem, text: String) -> TreeItem:
	if item == null:
		return null
	if item.get_text(0).contains(text):
		return item
	for child in item.get_children():
		var found := _find_item(child, text)
		if found:
			return found
	return null


func _ui_screen_test() -> void:
	EditorInterface.edit_resource(load("res://page.html"))
	await _frames(90)
	var base := EditorInterface.get_base_control()
	var panes := _find_all(base, "HtmlUIStylesPane", [])
	_check("the UI screen has a Styles pane", not panes.is_empty())
	if panes.is_empty():
		return
	var pane: Control = panes[0]
	# The Styles pane is in the bottom panel (task 733) and the element tree is a dock below Scene (task 730): the screen knows both.
	var screen: Node = _find_all(base, "HtmlUIEditor", [])[0]
	screen.show_styles(true)
	# The bottom panel opens at a strip: a taller one, as a user would drag it, so the rules and their swatches are on screen.
	var split: Node = screen.get_styles_dock().get_parent()
	while split != null and not split is SplitContainer:
		split = split.get_parent()
	if split != null:
		split.split_offset = -460
	await _frames(30)
	var dom: Tree = screen.get_dom_tree()
	var item := _find_item(dom.get_root(), "#box")
	_check("the DOM tree has #box", item != null)
	if item == null:
		return
	item.select(0)
	await _frames(90)
	var swatches := []
	for s: BaseButton in _find_all(pane, "ColorPresetButton", []):
		if s.is_visible_in_tree():
			swatches.push_back(s)
	_check("colour values have a swatch (color, background-color, border-color)", swatches.size() >= 3, str(swatches.size()))
	await _shot("08-ui-styles-pane")
	if swatches.is_empty():
		return
	var swatch: Control = swatches[0]
	_check("a var() value shows the colour it resolves to", swatch.get_tooltip(Vector2()).begins_with("var(--text)"), swatch.get_tooltip(Vector2()))
	await _pause()
	# The pane is in the bottom panel (task 733), a strip: scroll the swatch into it, as a user would.
	var holder: Node = swatch.get_parent()
	while holder != null and not holder is ScrollContainer:
		holder = holder.get_parent()
	if holder != null:
		holder.ensure_control_visible(swatch)
		await _frames(5)
	await _click(swatch)
	await _frames(10)
	var popup: Window = null
	for w: Window in _find_all(pane, "PopupPanel", []):
		popup = w
	_check("the swatch opens a colour picker", popup != null and popup.visible)
	if popup == null:
		return
	var picker: Node = _find_all(popup, "ColorPicker", [])[0]
	var header := _button_with(picker, "Stylesheet variables")
	_check("it has the Stylesheet variables section", header != null)
	if header == null:
		return
	_check("folded until opened", not header.button_pressed and _visible_swatches(picker).is_empty())
	await _shot("08b-ui-picker-folded")
	header.button_pressed = true
	await _pause()
	await _shot("09-ui-picker-open")
	await _filter_for(picker, "brand")
	await _pause()
	# The popup opens below the swatch and the unfolded picker is taller than what is left of the screen: move it up so the click lands.
	popup.position.y = 20
	await _frames(5)
	var brand := _name_button(picker, "--brand")
	_check("--brand listed", brand != null)
	if brand:
		await _click(brand)
		await _frames(20)
		var css := FileAccess.get_file_as_string("res://theme.css")
		_check("picking a variable writes var(--name) into the stylesheet", css.contains("\tcolor: var(--brand);"), css)
		await _pause()
		await _shot("10-ui-picked-variable")
	# A free colour is written as a value.
	picker.color_changed.emit(Color(0.0, 1.0, 0.0))
	await _frames(20)
	var css2 := FileAccess.get_file_as_string("res://theme.css")
	_check("picking a free colour writes the value", css2.contains("\tcolor: #00ff00;"), css2)
	popup.hide()
	await _frames(5)
	await _shorthand_test(dom, pane)


# A colour inside a shorthand has a swatch, and a free pick keeps the notation of the value it replaces.
func _shorthand_test(dom: Tree, pane: Control) -> void:
	var item := _find_item(dom.get_root(), "#edge")
	_check("the DOM tree has #edge", item != null)
	if item == null:
		return
	item.select(0)
	await _frames(60)
	var swatches := []
	for s: BaseButton in _find_all(pane, "ColorPresetButton", []):
		if s.is_visible_in_tree():
			swatches.push_back(s)
	await _shot("11-ui-shorthand-swatches")
	var tips := []
	for s: Control in swatches:
		tips.push_back(s.get_tooltip(Vector2()))
	var has_border := false
	for tip: String in tips:
		has_border = has_border or tip.begins_with("1px solid var(--brand)")
	_check("border: 1px solid var(--brand) has a swatch", has_border, str(tips))
	var outline: Control = null
	for s: Control in swatches:
		if s.get_tooltip(Vector2()).begins_with("rgb(10, 20, 30)"):
			outline = s
	_check("outline-color: rgb(10, 20, 30) has a swatch", outline != null, str(tips))
	if outline == null:
		return
	await _click(outline)
	await _frames(10)
	var popup: Window = null
	for w: Window in _find_all(pane, "PopupPanel", []):
		popup = w
	if popup == null or not popup.visible:
		_check("the swatch opens a colour picker", false)
		return
	var picker: Node = _find_all(popup, "ColorPicker", [])[0]
	picker.color_changed.emit(Color(0.0, 1.0, 0.0))
	await _frames(20)
	var css := FileAccess.get_file_as_string("res://theme.css")
	_check("a free pick over rgb() is written as rgb()", css.contains("\toutline-color: rgb(0, 255, 0);"), css)
	await _shot("12-ui-shorthand-picked")
	popup.hide()
	await _frames(5)
	# One swatch for each colour of a list: the shadow has two, and the second one picks its own part.
	var shadow := []
	for s: BaseButton in _find_all(pane, "ColorPresetButton", []):
		if s.is_visible_in_tree() and s.get_tooltip(Vector2()).begins_with("0 0 4px"):
			shadow.push_back(s)
	_check("box-shadow with two colours has two swatches", shadow.size() == 2, str(shadow.size()))
	await _shot("14-ui-two-swatches")
	if shadow.size() != 2:
		return
	await _click(shadow[1])
	await _frames(10)
	popup = null
	for w: Window in _find_all(pane, "PopupPanel", []):
		popup = w
	picker = _find_all(popup, "ColorPicker", [])[0]
	picker.color_changed.emit(Color(0.0, 0.0, 1.0))
	await _frames(20)
	css = FileAccess.get_file_as_string("res://theme.css")
	_check("the second swatch writes the second colour and leaves the first", css.contains("box-shadow: 0 0 4px #ff0000, 2px 2px 6px #0000ff;"), css)
	await _shot("15-ui-second-swatch-picked")
	popup.hide()
	await _frames(5)
	await _shot("16-ui-second-swatch-written")
