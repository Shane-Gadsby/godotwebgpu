@tool
extends EditorPlugin

# The UI screen's preview matrix (task 657) in a real, windowed editor. MATRIX_TEST=1 runs the checks, 2 checks that a second editor finds
# what the first left, "look" takes the pictures. Lines: "[MATRIX-TEST] PASS|FAIL <name> <detail>".

const PAGE := "res://page.html"

var base: Control
var failures := 0
var passes := 0

func _enter_tree() -> void:
	base = EditorInterface.get_base_control()
	if OS.get_environment("MATRIX_TEST") != "":
		_run.call_deferred()

func log_(m: String) -> void:
	print("[MATRIX-TEST] ", m)

func check(name: String, ok: bool, detail := "") -> void:
	if ok:
		passes += 1
	else:
		failures += 1
	log_("%s %s %s" % ["PASS" if ok else "FAIL", name, detail])

func frames(n := 6) -> void:
	for i in n:
		await get_tree().process_frame
	await get_tree().create_timer(0.15).timeout

func ui() -> Control:
	var a: Array = base.find_children("*", "HtmlUIEditor", true, false)
	return a[0] if a.size() > 0 else null

func shot(name: String) -> void:
	var dir: String = OS.get_environment("MATRIX_SHOTS")
	if dir == "":
		return
	await frames(10)
	base.get_viewport().get_texture().get_image().save_png(dir.path_join(name + ".png"))

func click(pos: Vector2, button := MOUSE_BUTTON_LEFT) -> void:
	var m := InputEventMouseMotion.new()
	m.position = pos
	m.global_position = pos
	Input.parse_input_event(m)
	await frames(2)
	for down in [true, false]:
		var b := InputEventMouseButton.new()
		b.position = pos
		b.global_position = pos
		b.button_index = button
		b.pressed = down
		b.button_mask = (1 << (button - 1)) if down else 0
		Input.parse_input_event(b)
		await frames(3)

# The cells, once every one on screen is up to date.
func cells(u: Control) -> Array:
	await frames(12)
	u.reload_matrix()
	await frames(4)
	return u.get_matrix_report()

func style(cell: Dictionary, selector: String, property: String) -> String:
	var view: Control = cell["view"]
	var e = view.query_selector(selector)
	return view.get_computed_style(e, property) if e else "(none)"

func width_of(cell: Dictionary, selector: String) -> float:
	var e = cell["view"].query_selector(selector)
	return e.get_bounding_rect().size.x if e else -1.0

# Where an element of a cell's page is on the editor's screen.
func on_screen(cell: Dictionary, selector: String) -> Vector2:
	var e = cell["view"].query_selector(selector)
	return cell["rect"].position + e.get_bounding_rect().get_center() * float(cell["zoom"])

func choose(cell: Dictionary, submenu: String, item: String) -> bool:
	var button: MenuButton = cell["menu"]
	button.show_popup()
	await frames(3)
	var menu: PopupMenu = button.get_popup()
	if submenu != "":
		for i in menu.item_count:
			if menu.get_item_text(i) == submenu:
				menu = menu.get_item_submenu_node(i)
				break
	for i in menu.item_count:
		if menu.get_item_text(i) == item:
			menu.id_pressed.emit(menu.get_item_id(i))
			button.get_popup().hide()
			await frames(4)
			return true
	button.get_popup().hide()
	return false

func _run() -> void:
	await get_tree().create_timer(4.0).timeout
	var mode: String = OS.get_environment("MATRIX_TEST")
	var page: String = OS.get_environment("MATRIX_PAGE")
	if page == "":
		page = PAGE
	EditorInterface.edit_resource(load(page))
	EditorInterface.set_main_screen_editor("UI")
	await frames(30)
	var u := ui()
	if mode == "1":
		await run_checks(u)
	elif mode == "2":
		await run_restore(u)
	else:
		await run_looks(u)
	log_("SUMMARY %d passed, %d failed" % [passes, failures])
	get_tree().quit(failures)

func run_checks(u: Control) -> void:
	var button: Array = u.find_children("MatrixTool", "Button", true, false)
	check("the toolbar has a Matrix button with its key in the tooltip", button.size() == 1 and "Ctrl" in (button[0] as Button).tooltip_text)
	check("the command opens the matrix", u.run_command("html_ui/preview_matrix") and u.is_matrix_active())
	check("the toolbar button shows it", button.size() == 1 and (button[0] as Button).button_pressed)
	var c: Array = await cells(u)
	check("the first open is the set of screens", c.size() == 6, str(c.size()))
	if c.size() < 6:
		return
	var sizes := []
	for cell in c:
		sizes.append(Vector2i(cell["view"].size))
	check("each cell's page has its own size", sizes.has(Vector2i(3440, 1440)) and sizes.has(Vector2i(390, 844)), str(sizes))
	var narrow := 0
	var wide := 0
	for cell in c:
		if cell["paused"]:
			continue
		var colour := style(cell, "#w", "color")
		if cell["view"].size.x <= 500:
			narrow += 1
			check("a media query answers for the cell's own width (%s)" % cell["title"], colour == "rgb(255, 0, 0)", colour)
		else:
			wide += 1
			check("and not for a wide one (%s)" % cell["title"], colour == "rgb(0, 0, 0)", colour)
	check("both narrow and wide cells were on screen", narrow > 0 and wide > 0, "%d narrow, %d wide" % [narrow, wide])
	for cell in c:
		if cell["setup"]["cutout"] == 2 and not cell["paused"]:
			check("a notched cell has its safe area inset", style(cell, "#n", "padding-left") == "0px" and cell["view"].get_env_variable("safe-area-inset-top") == "47px", cell["view"].get_env_variable("safe-area-inset-top"))
		if cell["setup"]["cutout"] == 3 and not cell["paused"]:
			check("a sideways notch moves env(safe-area-inset-left)", style(cell, "#n", "padding-left") == "47px", style(cell, "#n", "padding-left"))
	check("the overflow finder runs in the cells", int(c[0]["overflows"]) >= 1, str(c[0]["overflows"]))

	# A click in one cell selects the element in all of them and in the editor.
	var first: Dictionary = c[0]
	await click(on_screen(first, "#b"))
	c = await cells(u)
	var state: Dictionary = u.get_preview_state()
	check("a click in a cell selects in the editor", state["selected_node"] >= 0, str(state["selected_node"]))
	var all_selected := true
	for cell in c:
		if not cell["paused"] and cell["selected"].size() != 1:
			all_selected = false
	check("every cell on screen outlines the selection", all_selected)

	# Themes, languages, text size, motion, state, prompts.
	check("the Themes set applies", u.apply_matrix_preset("Themes"))
	c = await cells(u)
	check("its light and dark cells answer prefers-color-scheme", style(c[0], "#t", "color") == "rgb(0, 0, 0)" and style(c[1], "#t", "color") == "rgb(0, 255, 0)", "%s / %s" % [style(c[0], "#t", "color"), style(c[1], "#t", "color")])
	u.apply_matrix_preset("Accessibility")
	c = await cells(u)
	check("200% text is twice as large", width_of(c[1], "#t") > width_of(c[0], "#t") * 1.8, "%f / %f" % [width_of(c[1], "#t"), width_of(c[0], "#t")])
	check("reduced motion is answered in its cell only", style(c[3], "#t", "margin-left") == "7px" and style(c[0], "#t", "margin-left") != "7px")
	u.apply_matrix_preset("Languages")
	c = await cells(u)
	check("the languages are the plain one, two pseudo-locales and the project's", c.size() == 4, str(c.size()))
	if c.size() == 4:
		check("the long pseudo-locale lengthens the text", width_of(c[1], "#plain") > width_of(c[0], "#plain") * 1.2, "%f / %f" % [width_of(c[1], "#plain"), width_of(c[0], "#plain")])
		check("the pseudo right-to-left cell reads right to left", style(c[2], "#t", "direction") == "rtl", style(c[2], "#t", "direction"))
		check("the plain cell reads left to right", style(c[0], "#t", "direction") == "ltr", style(c[0], "#t", "direction"))
		check("a project locale translates its cell", width_of(c[3], "#t") > width_of(c[0], "#t") * 2.0, "%f / %f" % [width_of(c[3], "#t"), width_of(c[0], "#t")])
	u.apply_matrix_preset("States of the selection")
	c = await cells(u)
	await click(on_screen(c[0], "#b"))
	c = await cells(u)
	check("the Hover cell holds :hover on the selection", style(c[1], "#b", "color") == "rgb(0, 0, 255)", style(c[1], "#b", "color"))
	check("the Normal cell does not", style(c[0], "#b", "color") != "rgb(0, 0, 255)", style(c[0], "#b", "color"))
	check("the Disabled cell disables it", style(c[4], "#b", "color") == "rgb(128, 128, 128)", style(c[4], "#b", "color"))
	await click(on_screen(c[0], "#w"))
	c = await cells(u)
	check("another selection gives the disabled element back", style(c[4], "#b", "color") != "rgb(128, 128, 128)", style(c[4], "#b", "color"))
	u.apply_matrix_preset("Input prompts")
	c = await cells(u)
	check("a keyboard cell and a pad cell answer :-godot-device", style(c[0], "#pad", "display") == "none" and style(c[1], "#pad", "display") == "block", "%s / %s" % [style(c[0], "#pad", "display"), style(c[1], "#pad", "display")])

	# A cell's own menu.
	u.apply_matrix_preset("Themes")
	c = await cells(u)
	check("a cell's menu has the text sizes", await choose(c[0], "Text size", "200%"))
	c = await cells(u)
	check("and choosing one changes that cell only", int(c[0]["setup"]["text_scale"]) == 2 and float(c[1]["setup"]["text_scale"]) == 1.0, str(c[0]["setup"]["text_scale"]))
	var count := c.size()
	check("a cell can be removed", await choose(c[0], "", "Remove Cell"))
	c = await cells(u)
	check("one cell fewer", c.size() == count - 1, str(c.size()))

	# An edit reaches every cell.
	var text := FileAccess.get_file_as_string(PAGE)
	u.set_file_text(PAGE, text.replace(">width<", ">changed words<"))
	c = await cells(u)
	var all_changed := true
	for cell in c:
		var e = cell["view"].query_selector("#w")
		if not cell["paused"] and (e == null or e.get_text_content() != "changed words"):
			all_changed = false
	check("an edit of the page shows in every cell on screen", all_changed)

	# Off-screen cells pause; the number of cells is capped.
	u.apply_matrix_preset("Screens")
	var sizes_option: Array = u.find_children("*", "OptionButton", true, false).filter(func(o): return o.item_count == 4 and o.get_item_text(3) == "Actual size")
	check("the cell size menu is found", sizes_option.size() == 1)
	if sizes_option.size() == 1:
		sizes_option[0].select(3)
		sizes_option[0].item_selected.emit(3)
	c = await cells(u)
	var paused := c.filter(func(cell): return cell["paused"])
	check("cells out of sight are paused", paused.size() > 0, "%d of %d" % [paused.size(), c.size()])
	if paused.size() > 0:
		var last: Dictionary = c[c.size() - 1]
		var loads: int = last["loads"]
		u.set_file_text(PAGE, text)
		c = await cells(u)
		check("a paused cell is not reloaded by an edit", c[c.size() - 1]["paused"] and c[c.size() - 1]["loads"] == loads, "%d -> %d" % [loads, c[c.size() - 1]["loads"]])
		var scrolls: Array = u.find_children("*", "HtmlUIMatrix", true, false)[0].find_children("*", "HFlowContainer", true, false).filter(func(f): return f.get_parent() is ScrollContainer).map(func(f): return f.get_parent())
		(scrolls[0] as ScrollContainer).scroll_vertical = 100000
		(scrolls[0] as ScrollContainer).scroll_horizontal = 100000
		c = await cells(u)
		check("scrolled to, it runs and catches up", not c[c.size() - 1]["paused"] and c[c.size() - 1]["loads"] > loads and not c[c.size() - 1]["stale"])
		(scrolls[0] as ScrollContainer).scroll_vertical = 0
	if sizes_option.size() == 1:
		sizes_option[0].select(0)
		sizes_option[0].item_selected.emit(0)
	var add: Array = u.find_children("*", "MenuButton", true, false).filter(func(b): return b.text == "Add Cell")
	check("Add Cell is there", add.size() == 1)
	if add.size() == 1:
		for i in 10:
			add[0].get_popup().id_pressed.emit(0)
			await frames(1)
	c = await cells(u)
	check("the matrix stops at 12 cells", c.size() == 12, str(c.size()))

	# Design is the single preview's: it closes the matrix.
	u.run_command("html_ui/design_mode")
	await frames(8)
	check("switching Design on goes back to the single preview", not u.is_matrix_active() and u.get_designer_state()["active"])
	u.run_command("html_ui/design_mode")
	u.run_command("html_ui/preview_matrix")
	await frames(8)
	check("and the matrix comes back as it was", u.is_matrix_active() and u.get_matrix_report().size() == 12)
	await shot("test_matrix")

	# What the second editor must find.
	u.apply_matrix_preset("Themes")
	c = await cells(u)
	await choose(c[0], "Language", "fr")
	u.run_command("html_ui/preview_matrix")
	check("the command closes it", not u.is_matrix_active())
	var page_views: Array = u.find_children("*", "SpinBox", true, false)
	check("the single preview's size boxes work again", page_views.size() >= 2 and page_views[0].editable)

func run_restore(u: Control) -> void:
	u.run_command("html_ui/preview_matrix")
	var c: Array = await cells(u)
	check("the next editor finds the cells the project was left with", c.size() == 3 and c[0]["setup"]["locale"] == "fr" and c[1]["setup"]["color_scheme"] == 2, str(c.size()))

func run_looks(u: Control) -> void:
	u.run_command("html_ui/preview_matrix")
	await cells(u)
	await shot("1_screens")
	for set_name in ["Themes", "Languages", "Accessibility"]:
		u.apply_matrix_preset(set_name)
		await cells(u)
		await shot("2_" + set_name.to_lower())
	u.apply_matrix_preset("Screens")
	var c: Array = await cells(u)
	var button = c[1]["view"].query_selector("button")
	if button:
		await click(on_screen(c[1], "button"))
	u.apply_matrix_preset("States of the selection")
	await cells(u)
	await shot("3_states")
	c = await cells(u)
	c[0]["menu"].show_popup()
	await shot("4_cell_menu")
	c[0]["menu"].get_popup().hide()
	check("pictures taken", true)
