@tool
extends EditorPlugin

# The UI screen's one command list (task 729) in a real, windowed editor: every action has a shortcut and a palette entry, no default key
# clashes with Godot's own, a few shortcuts press through (Source, tabs, device size, Design, Duplicate and Delete in the element tree), the
# right-click menus of the element tree and the page open and run a command, and the command palette and Editor Settings > Shortcuts show
# the list. CMD_TEST=1 runs it and quits with the number of failed checks; CMD_PAGE is the res:// page, CMD_SHOTS a folder for screenshots.
# Lines: "[CMD-TEST] PASS|FAIL <name> <detail>".

var base: Control
var failures := 0
var passes := 0

func _enter_tree() -> void:
	base = EditorInterface.get_base_control()
	if OS.get_environment("CMD_TEST") == "1":
		_run.call_deferred()

func log_(m: String) -> void:
	print("[CMD-TEST] ", m)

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

# The cascade's tabs are in the Styles dock of the bottom panel (task 733), not inside the UI screen.
func find_tabs() -> TabContainer:
	if not ui().has_method("get_tabs"):
		# A build from before task 733: the tabs are inside the screen.
		for c in ui().find_children("*", "TabContainer", true, false):
			if c.get_tab_count() >= 8:
				return c
		return null
	return ui().get_tabs()

# The element tree is in a dock below Scene (task 730), not inside the UI screen.
func find_dom_tree() -> Tree:
	return ui().get_dom_tree()

# Source and the cascade are docks of the bottom panel since task 733; before it these do nothing.
func show_source(u: Control, on: bool) -> void:
	if u.has_method("show_source"):
		u.show_source(on)

func show_styles(u: Control, on: bool) -> void:
	if u.has_method("show_styles"):
		u.show_styles(on)

# The Source view is in the Source dock of the bottom panel (task 733).
func code_edit() -> CodeEdit:
	if not ui().has_method("get_source_dock"):
		for c in ui().find_children("*", "CodeEdit", true, false):
			if c.get_parent() != null and c.get_parent().get_class() == "SplitContainer":
				return c
		return null
	# The dock keeps one editor per file it has shown (task 404) and only the file it shows has its editor's visible flag set. The flags,
	# not is_visible_in_tree(): the dock itself may be behind another tab.
	var dock: Node = ui().get_source_dock()
	for c in dock.find_children("*", "CodeEdit", true, false):
		var n: Node = c
		while n != dock and (not n is CanvasItem or n.visible):
			n = n.get_parent()
		if n == dock:
			return c
	return null

func shot(name: String) -> void:
	var dir: String = OS.get_environment("CMD_SHOTS")
	if dir == "":
		return
	await frames(4)
	base.get_viewport().get_texture().get_image().save_png(dir.path_join(name + ".png"))

func walk(item: TreeItem, out: Array) -> void:
	while item:
		out.append(item)
		walk(item.get_first_child(), out)
		item = item.get_next()

func items() -> Array:
	var out: Array = []
	walk(find_dom_tree().get_root().get_first_child(), out)
	return out

func select_item(text: String) -> TreeItem:
	for it in items():
		if it.get_text(0).begins_with(text):
			it.select(0)
			await frames(4)
			return it
	return null

# Presses a key (Ctrl is Command on a Mac, which this does not run on).
func press(code: Key, ctrl := false, alt := false, shift := false) -> void:
	var e: InputEventKey = InputEventKey.new()
	e.keycode = code
	e.physical_keycode = code
	e.ctrl_pressed = ctrl
	e.alt_pressed = alt
	e.shift_pressed = shift
	e.pressed = true
	Input.parse_input_event(e)
	await frames(3)
	var r: InputEventKey = e.duplicate() as InputEventKey
	r.pressed = false
	Input.parse_input_event(r)
	await frames(3)

func click(pos: Vector2, button := MOUSE_BUTTON_LEFT) -> void:
	var m: InputEventMouseMotion = InputEventMouseMotion.new()
	m.position = pos
	m.global_position = pos
	Input.parse_input_event(m)
	await frames(2)
	for down in [true, false]:
		var b: InputEventMouseButton = InputEventMouseButton.new()
		b.position = pos
		b.global_position = pos
		b.button_index = button
		b.pressed = down
		b.button_mask = (1 << (button - 1)) if down else 0
		Input.parse_input_event(b)
		await frames(3)

func menu_texts(menu: PopupMenu) -> Array:
	var out: Array = []
	for i in menu.item_count:
		if not menu.is_item_separator(i):
			out.append(menu.get_item_text(i))
			var sub: PopupMenu = menu.get_item_submenu_node(i)
			if sub:
				for j in sub.item_count:
					out.append(sub.get_item_text(j))
	return out

func menu_item(menu: PopupMenu, text: String) -> int:
	for i in menu.item_count:
		if menu.get_item_text(i) == text:
			return i
	return -1

func run_list_checks(u: Control) -> void:
	if not u.has_method("get_command_report"):
		check("the screen has a command list", false, "no get_command_report()")
		return
	var r: Dictionary = u.get_command_report()
	check("the command list has the toolbar, the designer, the panels and the Source view", r["count"] > 60, "%d commands" % r["count"])
	check("every command has a shortcut in Editor Settings", r["without_shortcut"].is_empty(), str(r["without_shortcut"]))
	check("every command has a command palette entry", r["without_palette_entry"].is_empty(), str(r["without_palette_entry"]))
	check("no default key clashes with another command or one of Godot's own (%d of Godot's checked)" % r["rival_count"], r["conflicts"].is_empty(), str(r["conflicts"]))
	check("Godot's own shortcuts were found to compare with", r["rival_count"] > 50, "%d" % r["rival_count"])
	log_("godot shortcut sections: " + str(r["godot_sections"]))

func run_key_checks(u: Control) -> void:
	var edit: CodeEdit = code_edit()
	check("the Source view is found", edit != null)
	if edit == null:
		return
	var tabs: TabContainer = find_tabs()
	# Show or Hide Source: Ctrl+Alt+S.
	show_source(u, true)
	await frames(4)
	var was: bool = edit.is_visible_in_tree()
	await press(KEY_S, true, true)
	await frames(3)
	var hid: bool = was and not edit.is_visible_in_tree()
	check("Ctrl+Alt+S hides the Source (the bottom panel closes)", hid)
	await press(KEY_S, true, true)
	await frames(3)
	check("Ctrl+Alt+S shows it again", hid and edit.is_visible_in_tree())
	# Panels: Ctrl+Alt+4 is Changes, Ctrl+Alt+1 Styles.
	await press(KEY_4, true, true)
	check("Ctrl+Alt+4 shows the Changes panel", tabs.get_tab_title(tabs.current_tab) == "Changes", tabs.get_tab_title(tabs.current_tab))
	await press(KEY_1, true, true)
	check("Ctrl+Alt+1 shows the Styles panel", tabs.get_tab_title(tabs.current_tab) == "Styles", tabs.get_tab_title(tabs.current_tab))
	# Preview size and zoom.
	var spins: Array = u.find_children("*", "SpinBox", true, false)
	await press(KEY_3, true, true, true)
	var phone: bool = int(spins[0].value) == 390 and int(spins[1].value) == 844
	check("Ctrl+Alt+Shift+3 sizes the preview as a phone", phone, "%d x %d" % [spins[0].value, spins[1].value])
	await press(KEY_2, true, true, true)
	check("Ctrl+Alt+Shift+2 sizes it 1280 x 720", phone and int(spins[0].value) == 1280 and int(spins[1].value) == 720, "%d x %d" % [spins[0].value, spins[1].value])
	# Design on the canvas.
	await press(KEY_D, true, true)
	var design_on: bool = u.get_designer_state()["active"] == true
	check("Ctrl+Alt+D switches Design on", design_on)
	await press(KEY_D, true, true)
	check("Ctrl+Alt+D switches it off", design_on and u.get_designer_state()["active"] == false)
	# Duplicate and Delete in the element tree: the keys are shortcuts now.
	var tree: Tree = find_dom_tree()
	var picked: TreeItem = await select_item("button")
	check("an element is picked in the tree", picked != null)
	if picked == null:
		return
	var before: int = items().size()
	tree.grab_focus()
	await frames(2)
	await press(KEY_D, true)
	var duplicated: bool = items().size() == before + 1
	check("Ctrl+D in the element tree duplicates the element", duplicated, "%d -> %d" % [before, items().size()])
	await press(KEY_DELETE)
	check("Delete in the element tree removes it again", duplicated and items().size() == before, "%d" % items().size())
	# Escape on the canvas: Design on, an element selected, the canvas focused.
	await press(KEY_D, true, true)
	await select_item("button")
	var overlays: Array = u.find_children("*", "HtmlUIDesignOverlay", true, false)
	if overlays.size() > 0:
		(overlays[0] as Control).grab_focus()
		await frames(2)
		await press(KEY_ESCAPE)
		check("Escape on the canvas clears the selection", u.get_preview_state()["selected_node"] == -1, str(u.get_preview_state()["selected_node"]))
	await press(KEY_D, true, true)

func run_menu_checks(u: Control) -> void:
	if not u.has_method("get_context_menu"):
		check("the screen has right-click menus", false, "no get_context_menu()")
		return
	var tree: Tree = find_dom_tree()
	var item: TreeItem = await select_item("button")
	if item == null:
		check("an element is picked in the tree for the menu", false)
		return
	# The element tree's menu: right click on a row.
	tree.scroll_to_item(item)
	await frames(3)
	var rect: Rect2 = tree.get_item_area_rect(item, 0)
	var at: Vector2 = tree.get_global_position() + rect.position + Vector2(rect.size.x * 0.5, rect.size.y * 0.5)
	await click(at, MOUSE_BUTTON_RIGHT)
	var menu: PopupMenu = u.get_context_menu()
	check("a right click on the element tree opens a menu", menu != null and menu.visible)
	if menu == null or not menu.visible:
		return
	var texts: Array = menu_texts(menu)
	log_("tree menu: " + str(texts))
	for want in ["Duplicate Element", "Delete Element", "Move Element Up", "Wrap in a Box", "Select Parent Element", "Add Class...", "Connect a Click Event", "Show in Source"]:
		check("the tree menu offers " + want, texts.has(want))
	check("the tree menu has the Add Element submenu", texts.has("div") and texts.has("button"))
	var idx: int = menu_item(menu, "Duplicate Element")
	check("Duplicate Element has its key beside it", idx >= 0 and menu.get_item_shortcut(idx) != null and menu.get_item_shortcut(idx).get_as_text().contains("D"))
	await shot("tree_menu")
	var before: int = items().size()
	if OS.get_environment("CMD_DEBUG") != "":
		log_("menu duplicate: item '%s', selected node %s (%s)" % [item.get_text(0), str(u.get_preview_state()["selected_node"]), str(u.get_preview_state().get("selected_id", ""))])
	menu.id_pressed.emit(menu.get_item_id(idx))
	menu.hide()
	await frames(6)
	check("choosing Duplicate Element from the menu duplicates it", items().size() == before + 1, "%d -> %d" % [before, items().size()])
	# A menu with nothing selected: the items are grey and say why.
	find_dom_tree().deselect_all()
	u.run_command("html_ui/deselect")
	await frames(4)
	await click(Vector2(find_dom_tree().get_global_position() + Vector2(8, find_dom_tree().size.y - 6)), MOUSE_BUTTON_RIGHT)
	menu = u.get_context_menu()
	idx = menu_item(menu, "Delete Element")
	check("with nothing selected Delete Element is grey and says why", idx >= 0 and menu.is_item_disabled(idx) and menu.get_item_tooltip(idx).begins_with("Select an element"), menu.get_item_tooltip(idx))
	await shot("tree_menu_nothing_selected")
	menu.hide()
	await frames(3)
	# The page's menu: right click on the preview.
	var view: Control = u.find_children("*", "HtmlView", true, false)[0]
	var vr: Rect2 = view.get_global_rect()
	var picked_page: bool = false
	for p in [Vector2(0.5, 0.15), Vector2(0.5, 0.3), Vector2(0.5, 0.5), Vector2(0.3, 0.2)]:
		await click(vr.position + vr.size * p, MOUSE_BUTTON_RIGHT)
		menu = u.get_context_menu()
		if menu.visible and u.get_preview_state()["selected_node"] >= 0:
			picked_page = true
			break
		menu.hide()
	check("a right click on the page selects the element under it and opens the menu", picked_page, str(u.get_preview_state()["selected_id"]))
	if picked_page:
		var page_texts: Array = menu_texts(menu)
		check("the page's menu is the same list as the tree's", page_texts == texts, str(page_texts))
		await shot("page_menu")
		menu.hide()
		await frames(3)

# Where Source and the cascade are: two docks of Godot's bottom panel (task 733), kept across closing, floating and leaving the screen.
func run_bottom_checks(u: Control) -> void:
	if not u.has_method("get_source_dock"):
		check("Source and the cascade have docks of the bottom panel", false, "this build has them inside the UI screen")
		return
	var src: Control = u.get_source_dock()
	var sty: Control = u.get_styles_dock()
	check("Source and the cascade have docks of their own", src != null and sty != null)
	if src == null or sty == null:
		return
	var panel: Node = src.get_parent()
	var titles: Array = []
	if panel is TabContainer:
		for i in panel.get_tab_count():
			titles.append(panel.get_tab_title(i))
	check("both are tabs of the bottom panel, with Output and Debugger", sty.get_parent() == panel and panel is TabContainer and "Output" in titles and "HTML Source" in titles and "HTML Styles" in titles, "%s: %s" % [panel.get_class() if panel else "none", str(titles)])
	check("the screen has no Source, tabs or splitter of its own", not u.is_ancestor_of(code_edit()) and not u.is_ancestor_of(find_tabs()) and u.find_children("*", "SplitContainer", true, false).is_empty())
	# Closed to begin with: the page has the screen. A key or a click on the tab brings each up.
	u.show_source(false)
	u.show_styles(false)
	await frames(6)
	var closed: Dictionary = u.get_preview_state()
	check("with the bottom panel closed neither is on screen", not src.is_visible_in_tree() and not sty.is_visible_in_tree())
	await shot("bottom_closed")
	await press(KEY_S, true, true)
	await frames(6)
	var open_source: Dictionary = u.get_preview_state()
	check("Ctrl+Alt+S shows the Source tab, with the file and the caret over it", src.is_visible_in_tree() and not sty.is_visible_in_tree() and u.get_source_position().begins_with("Ln "), u.get_source_position())
	check("the page keeps its width when the bottom panel opens", is_equal_approx(open_source["preview_rect"].size.x, closed["preview_rect"].size.x), "%s -> %s" % [closed["preview_rect"], open_source["preview_rect"]])
	await shot("bottom_source")
	await press(KEY_1, true, true)
	await frames(6)
	check("Ctrl+Alt+1 shows the Styles tab in its place", sty.is_visible_in_tree() and not src.is_visible_in_tree() and u.get_tabs().get_tab_title(u.get_tabs().current_tab) == "Styles")
	await shot("bottom_styles")
	# Clicking a rule's file:line in the Styles pane, and Show in Source, bring the Source up.
	var item: TreeItem = null
	for it in items():
		if it.get_text(0).begins_with("button"):
			item = it
			break
	if item:
		item.select(0)
		await frames(6)
		u.show_source(false)
		await frames(4)
		check("Show in Source brings the Source tab up", u.run_command("html_ui/show_in_source"))
		await frames(6)
		check("... and it is showing", src.is_visible_in_tree() and u.get_preview_state()["selected_text"].begins_with("<button"), u.get_preview_state()["selected_text"])
	# Floating (the command Ctrl+Alt+B), and put back where it was.
	check("Float Source runs", u.run_command("html_ui/source_beside_preview"))
	await frames(8)
	check("Source is in a window of its own", u.is_source_floating() and code_edit().is_visible_in_tree())
	await shot("bottom_source_floating")
	check("Float Source runs again", u.run_command("html_ui/source_beside_preview"))
	await frames(8)
	check("Source is back in the bottom panel", not u.is_source_floating() and src.get_parent() == panel and src.is_visible_in_tree(), "parent %s" % src.get_parent())
	# Closed with the dock's own close and opened again: it is where it was (Godot's layout memory keeps the slot).
	src.close()
	await frames(4)
	check("a closed Source dock is gone", not src.is_visible_in_tree())
	src.make_visible()
	await frames(6)
	check("opened again it is the bottom panel's tab", src.get_parent() == panel and src.is_visible_in_tree())
	# The text and the cascade work with the Source in a tab that is not showing: a Styles edit writes the page and the Source holds the same text.
	u.show_styles(true)
	await frames(4)
	var before: String = code_edit().text
	check("the Source view holds the page while its tab is behind another", before.length() > 100 and not code_edit().is_visible_in_tree())
	await press(KEY_S, true, true)
	await frames(4)
	# Leaving the UI screen and coming back: the bottom panel is Godot's, it stays as it was.
	EditorInterface.set_main_screen_editor("2D")
	await frames(8)
	check("on another screen the bottom panel keeps its tab", src.is_visible_in_tree())
	EditorInterface.set_main_screen_editor("UI")
	await frames(10)
	u.show_source(false)
	await frames(4)

# Where the element tree is: a dock below Scene, with FileSystem (task 730), reached by every way the user has to select, kept across leaving the screen.
func run_dock_checks(u: Control) -> void:
	var dock: Control = u.get_elements_dock()
	var tree: Tree = u.get_dom_tree()
	check("the element tree has a dock of its own", dock != null and tree != null)
	if dock == null or tree == null:
		return
	check("the tree is in the dock and not on the UI screen", dock.is_ancestor_of(tree) and not u.is_ancestor_of(tree))
	# Below Scene: the same tab container as the FileSystem dock, and its tab is the one showing when the UI screen is open.
	var scene_tabs: TabContainer = dock.get_parent() as TabContainer
	var titles: Array = []
	if scene_tabs:
		for i in scene_tabs.get_tab_count():
			titles.append(scene_tabs.get_tab_title(i))
	check("the dock is a tab with FileSystem, below Scene", scene_tabs != null and "FileSystem" in titles and "HTML" in titles and not ("Scene" in titles), str(titles))
	await frames(6)
	check("the dock is on screen with the UI screen open", dock.is_visible_in_tree() and tree.is_visible_in_tree() and u.get_preview_state()["dom_shown"])
	await shot("dock_below_scene")
	# The page keeps its room: it is the whole screen under the toolbar (task 733), at any window width.
	var st: Dictionary = u.get_preview_state()
	check("the page has the whole width of the screen at %d px" % get_window().size.x, st["preview_rect"].size.x >= u.get_global_rect().size.x - 2, "page %s, screen %s" % [st["preview_rect"], u.get_global_rect()])
	check("the preview is at least 480 px wide", st["preview_rect"].size.x >= 480, "%s" % st["preview_rect"])
	check("the screen fits the window (nothing is wider than it)", u.get_global_rect().end.x <= get_window().size.x + 1, "%s" % u.get_global_rect())

	# Dock to designer.
	var item: TreeItem = null
	for it in items():
		if it.get_text(0).begins_with("button"):
			item = it
			break
	check("the tree lists the page's elements", item != null)
	if item == null:
		return
	item.select(0)
	await frames(6)
	var chosen: String = u.get_preview_state()["selected_tag"]
	check("choosing an element in the dock selects it in the designer", chosen == "button", chosen)
	await shot("dock_select_from_tree")
	# Designer to dock: Select Parent from the designer's side, and a click on the page (the right click that opens the page menu selects
	# the element under the pointer).
	check("Select Parent runs", u.run_command("html_ui/select_parent"))
	await frames(6)
	var parent_tag: String = u.get_preview_state()["selected_tag"]
	check("a selection made in the designer moves the dock's", tree.get_selected() != null and tree.get_selected().get_text(0).begins_with(parent_tag) and parent_tag != "button", "designer %s, dock %s" % [parent_tag, tree.get_selected().get_text(0) if tree.get_selected() else "none"])
	var view_rect: Rect2 = u.get_preview_state()["preview_rect"]
	await click(view_rect.position + view_rect.size * 0.5, MOUSE_BUTTON_RIGHT)
	await frames(6)
	var after: TreeItem = tree.get_selected()
	var page_selected: String = u.get_preview_state()["selected_tag"]
	check("clicking the page selects that element in the dock too", after != null and after.get_text(0).begins_with(page_selected), "dock %s, designer %s" % [after.get_text(0) if after else "none", page_selected])
	await shot("dock_select_from_page")
	var page_menu: PopupMenu = u.get_context_menu()
	if page_menu:
		page_menu.hide()
	await frames(3)

	# The filter.
	var filter: LineEdit = u.get_dom_filter()
	filter.text = "button"
	filter.text_changed.emit("button")
	await frames(4)
	var shown := 0
	var hidden := 0
	for it in items():
		if it.is_visible():
			shown += 1
		else:
			hidden += 1
	check("the filter hides what does not match", shown > 0 and hidden > 0, "%d shown, %d hidden" % [shown, hidden])
	await shot("dock_filter")
	filter.text = ""
	filter.text_changed.emit("")
	await frames(3)

	# Closed and opened again: the dock keeps the selection, the filter and its place.
	var slot_before: int = dock.get_current_slot() if dock.has_method("get_current_slot") else -1
	var picked_text: String = tree.get_selected().get_text(0) if tree.get_selected() else ""
	dock.close()
	await frames(4)
	check("a closed dock is gone from the tab", not dock.is_visible_in_tree())
	dock.make_visible() # Opens it (as the Editor menu's Docks entry does) and brings its tab up.
	await frames(6)
	check("opened again it is back below Scene", dock.get_parent() == scene_tabs, "parent %s" % dock.get_parent())
	check("opened again it keeps the selection", tree.get_selected() != null and tree.get_selected().get_text(0) == picked_text, picked_text)
	# Leaving the UI screen and coming back.
	EditorInterface.set_main_screen_editor("2D")
	await frames(10)
	check("the dock is still there on another screen", dock.is_visible_in_tree() and tree.get_selected() != null)
	await shot("dock_on_2d_screen")
	if tree.get_selected() != null:
		var other: TreeItem = tree.get_selected().get_next_in_tree()
		if other:
			other.select(0)
			await frames(8)
			check("choosing an element in the dock from another screen shows the UI screen", u.is_visible_in_tree())
	EditorInterface.set_main_screen_editor("UI")
	await frames(10)
	check("back on the UI screen the selection is still the dock's", tree.get_selected() != null and u.get_preview_state()["selected_node"] == tree.get_selected().get_metadata(0))

	# Add Element Inside Selection...: one command that asks, in a menu with the palette's twenty elements (task 648 added eight).
	u.run_command("html_ui/add_element")
	await frames(6)
	var menu: PopupMenu = u.get_context_menu()
	check("Add Element Inside Selection... asks which element in a menu", menu != null and menu.visible and menu.item_count == 20 and menu.get_item_index(menu.get_item_id(0)) >= 0, "%d items" % (menu.item_count if menu else -1))
	await shot("add_element_menu")
	if menu:
		menu.hide()
	await frames(3)

# ---- The selected element in Godot's own Inspector (task 731) ----

func prop_editor(path: String) -> Control:
	for ep in EditorInterface.get_inspector().find_children("*", "EditorProperty", true, false):
		if String(ep.get_edited_property()) == path:
			return ep
	return null

func first_of(node: Node, cls: String) -> Node:
	var found: Array = node.find_children("*", cls, true, false)
	return found[0] if found.size() > 0 else null

func page_source() -> String:
	var ce: CodeEdit = code_edit()
	return ce.text if ce else ""

func run_inspector_checks(u: Control) -> void:
	var props = u.get_element_properties()
	check("the screen has an object for the Inspector", props != null)
	if props == null:
		return
	var insp = EditorInterface.get_inspector()
	var item: TreeItem = null
	for it in items():
		if it.get_text(0).begins_with("button"):
			item = it
			break
	check("the tree has a button to select", item != null)
	if item == null:
		return
	item.select(0)
	await frames(10)
	check("selecting an element in the dock shows it in the Inspector", insp.get_edited_object() == props, str(insp.get_edited_object()))
	check("the Inspector's title is the element", str(props.call("_get_editor_name")).begins_with("button"), str(props.call("_get_editor_name")))
	var paths: Array = []
	for p in props.get_property_list():
		if p.usage & PROPERTY_USAGE_EDITOR and not (p.usage & PROPERTY_USAGE_CATEGORY):
			paths.append(p.name)
	check("it has the groups of a beginner and the raw list", "element/id" in paths and "text/color" in paths and "box/width" in paths and "layout/display" in paths and "look/background_color" in paths and "raw_attributes/_add" in paths, str(paths.size()))
	await shot("inspector_element")
	check("the Inspector has built an editor for a row of each group", prop_editor("element/id") != null and prop_editor("text/color") != null and prop_editor("box/width") != null and prop_editor("layout/display") != null and prop_editor("look/background_color") != null)
	var tabs: TabContainer = find_tabs()
	var attributes_hidden := false
	for i in tabs.get_tab_count():
		if tabs.get_tab_title(i) == "Attributes":
			attributes_hidden = tabs.is_tab_hidden(i)
	check("the old Attributes tab is hidden, the Inspector has what it had", attributes_hidden)

	# A colour edit: one undo step, undo restores it.
	var ur = EditorInterface.get_editor_undo_redo()
	var hist = ur.get_history_undo_redo(ur.get_object_history_id(u))
	var before: String = page_source()
	var v0: int = hist.get_version()
	var ed: Control = prop_editor("look/background_color")
	var line: LineEdit = first_of(ed, "LineEdit") as LineEdit
	check("the colour row has a text field and a picker", line != null and first_of(ed, "ColorPickerButton") != null)
	if line == null:
		return
	line.text = "#336699"
	line.text_submitted.emit("#336699")
	await frames(10)
	check("a colour typed in the Inspector is in the page's source", page_source().contains("background-color: #336699"), page_source().substr(0, 0))
	check("the edit is one undo step with a name a person reads", hist.get_version() == v0 + 1 and hist.get_current_action_name() == "Set Background", "%d -> %d, '%s'" % [v0, hist.get_version(), hist.get_current_action_name()])
	insp.scroll_vertical = 100000
	await frames(4)
	await shot("inspector_color_edit")
	insp.scroll_vertical = 0
	var undone_ok: bool = hist.undo()
	await frames(8)
	check("undo restores the source as it was", page_source() == before and hist.get_version() == v0, "undo %s, version %d" % [undone_ok, hist.get_version()])
	check("undo with the Inspector open leaves it on the same element", insp.get_edited_object() == props and str(props.get("look/background_color")) != "#336699")
	hist.redo()
	await frames(8)
	check("redo writes it again", page_source().contains("background-color: #336699"))
	hist.undo()
	await frames(6)

	# The picker itself: open it, choose, close it.
	var picker: ColorPickerButton = first_of(prop_editor("text/color"), "ColorPickerButton") as ColorPickerButton
	if picker:
		var v1: int = hist.get_version()
		await click(picker.get_global_rect().get_center())
		await frames(6)
		check("the colour picker opens", picker.get_popup().visible)
		await shot("inspector_color_picker")
		var chosen := Color(1, 0.5, 0)
		picker.get_picker().color = chosen
		picker.get_picker().color_changed.emit(chosen)
		await frames(3)
		check("nothing is written while the picker is open", hist.get_version() == v1)
		picker.get_popup().hide()
		await frames(8)
		check("choosing in the colour picker writes the page once, when it closes", hist.get_version() == v1 + 1 and page_source().contains("color: #ff8000"), "%d -> %d" % [v1, hist.get_version()])
		hist.undo()
		await frames(6)

	# A number with its unit, and a dropdown.
	var width: Control = prop_editor("box/padding_top")
	var unit: OptionButton = first_of(width, "OptionButton") as OptionButton
	var slider: Control = first_of(width, "EditorSpinSlider") as Control
	check("a length is a number and a unit dropdown", unit != null and slider != null)
	if unit and slider:
		var v2: int = hist.get_version()
		slider.set_value(240.0)
		await frames(8)
		check("a length typed as a number is written with its unit", hist.get_version() == v2 + 1 and page_source().contains("padding-top: 240px"), "%d -> %d" % [v2, hist.get_version()])
		unit.select(1)
		unit.item_selected.emit(1)
		await frames(8)
		check("changing the unit rewrites the length", page_source().contains("padding-top: 240%"), "")
		hist.undo()
		hist.undo()
		await frames(8)
	var display: OptionButton = first_of(prop_editor("layout/display"), "OptionButton") as OptionButton
	if display:
		var v3: int = hist.get_version()
		var flex_index := -1
		for i in display.item_count:
			if display.get_item_text(i) == "flex":
				flex_index = i
		display.select(flex_index)
		display.item_selected.emit(flex_index)
		await frames(8)
		check("an enum is a dropdown of words", flex_index >= 0 and hist.get_version() == v3 + 1 and page_source().contains("display: flex"), "%d" % flex_index)
		hist.undo()
		await frames(6)

	# The raw attributes: add, edit, remove.
	var add_row: Control = prop_editor("raw_attributes/_add")
	check("the raw list has an Add Attribute row", add_row != null)
	if add_row:
		var lines: Array = add_row.find_children("*", "LineEdit", true, false)
		var add_button: Button = first_of(add_row, "Button") as Button
		var v4: int = hist.get_version()
		lines[0].text = "data-test"
		lines[1].text = "42"
		add_button.pressed.emit()
		await frames(10)
		check("adding a raw attribute writes it, one undo step", page_source().contains('data-test="42"') and hist.get_version() == v4 + 1, "%d -> %d" % [v4, hist.get_version()])
		var raw: Control = prop_editor("raw_attributes/data-test")
		check("the new attribute is a row with its own name", raw != null)
		props.open_section("raw_attributes", true)
		await frames(6)
		insp.scroll_vertical = 100000
		await frames(4)
		await shot("inspector_raw_attributes")
		props.open_section("raw_attributes", false)
		insp.scroll_vertical = 0
		raw = prop_editor("raw_attributes/data-test") # The rows were built again when the group was opened.
		if raw:
			var raw_line: LineEdit = first_of(raw, "LineEdit") as LineEdit
			raw_line.text = "43"
			raw_line.text_submitted.emit("43")
			await frames(8)
			check("editing a raw attribute writes it", page_source().contains('data-test="43"'))
			raw = prop_editor("raw_attributes/data-test")
			var remove: Button = first_of(raw, "Button") as Button
			remove.pressed.emit()
			await frames(10)
			check("removing a raw attribute takes it out of the page and the list", not page_source().contains("data-test") and prop_editor("raw_attributes/data-test") == null)
			hist.undo()
			hist.undo()
			hist.undo()
			await frames(8)
	check("everything undone leaves the page as it was", page_source() == before)

	# Add Class... asks in the Inspector.
	check("Add Class runs", u.run_command("html_ui/add_class"))
	await frames(10)
	var class_row: Control = prop_editor("element/class")
	var class_line: LineEdit = first_of(class_row, "LineEdit") as LineEdit
	check("Add Class... puts the caret in the Inspector's Classes field", class_line != null and class_line.has_focus(), str(get_viewport().gui_get_focus_owner()))
	await shot("inspector_add_class")
	class_row.get_viewport().gui_release_focus()
	# Selecting by another way (Select Parent) moves the Inspector too.
	var tag_before: String = u.get_preview_state()["selected_tag"]
	u.run_command("html_ui/select_parent")
	await frames(10)
	check("selecting another element changes what the Inspector shows", str(props.call("_get_editor_name")).begins_with(u.get_preview_state()["selected_tag"]) and not str(props.call("_get_editor_name")).begins_with(tag_before) and insp.get_edited_object() == props, str(props.call("_get_editor_name")))
	# Show Attributes in the Inspector.
	EditorInterface.inspect_object(EditorInterface.get_editor_settings(), "", true)
	await frames(4)
	u.run_command("html_ui/show_attributes")
	await frames(8)
	check("Show Attributes brings the element back to the Inspector", insp.get_edited_object() == props)

# ---- The Styles pane as the dev tools have it (task 732) ----

func styles_pane() -> Control:
	var root: Node = ui().get_styles_dock() if ui().has_method("get_styles_dock") else ui()
	for c in root.find_children("*", "HtmlUIStylesPane", true, false):
		return c
	return null

# The CheckBox, name field and value field of the first row of the pane that shows `property` in a rule with `selector`.
func style_row(pane: Control, selector: String, property: String) -> Dictionary:
	var lines: Array = pane.find_children("*", "HBoxContainer", true, false)
	for line in lines:
		var fields: Array = []
		var check: CheckBox = null
		for ch in line.get_children():
			if ch is CheckBox:
				check = ch
			elif ch.get_class() == "HtmlUIStyleField":
				fields.append(ch)
		if check == null or fields.size() != 2 or fields[0].text != property:
			continue
		# The selector of the block this row is in: the Label in the block's heading.
		var block: Node = line.get_parent().get_parent()
		var found_selector := ""
		for b in block.get_children():
			if b is HBoxContainer:
				for l in b.get_children():
					if l is Label and found_selector == "":
						found_selector = l.text
				break
		if selector == "" or found_selector == selector:
			return {"check": check, "name": fields[0], "value": fields[1], "selector": found_selector}
	return {}

func the_file_text(path: String) -> String:
	return FileAccess.get_file_as_string(path)

func run_styles_checks(u: Control) -> void:
	var pane: Control = styles_pane()
	check("the screen has a Styles pane", pane != null)
	if pane == null:
		return
	var tabs: TabContainer = find_tabs()
	show_styles(u, true)
	for i in tabs.get_tab_count():
		if tabs.get_tab_title(i) == "Styles":
			tabs.current_tab = i
	var item: TreeItem = null
	for it in items():
		if it.get_text(0).begins_with("button"):
			item = it
			break
	if item == null:
		check("a button to select for the Styles checks", false)
		return
	item.select(0)
	await frames(10)
	var rules: Array = pane.describe_rules()
	check("element.style comes first, then the rules in cascade order", rules.size() > 2 and str(rules[0]).begins_with("element.style"), str(rules.slice(0, 3)))
	var rows: Array = pane.describe_rows()
	var struck := false
	var inherited := false
	for r in rules:
		inherited = inherited or str(r).ends_with(" inherited")
	for r in rows:
		struck = struck or str(r).contains("| struck")
	check("overridden declarations are struck and inherited rules are listed", struck and inherited, "struck %s, inherited %s" % [struck, inherited])
	await shot("styles_pane")

	# A declaration of a rule in a style sheet: pick the first plain one of an author rule.
	var target_selector := ""
	var target_prop := ""
	var target_file := ""
	var sections: Array = pane.get_sections()
	for section in sections:
		if section.get("inherited", false):
			continue
		for rule in section["rules"]:
			if rule["kind"] != "link" or not rule.get("editable", false):
				continue
			var decls: Array = rule["decls"]
			for i in range(decls.size() - 1):
				var d: Dictionary = decls[i]
				if target_prop == "" and not d["disabled"] and not d["overridden"] and not d["invalid"] and not str(d["value"]).contains("var("):
					target_selector = rule["selector"]
					target_prop = d["property"]
					target_file = rule["file"]
	check("the page has a plain declaration in a style sheet to edit", target_prop != "", target_selector + " " + target_prop)
	if target_prop == "":
		return
	var row: Dictionary = style_row(pane, target_selector, target_prop)
	check("its row has a switch, a name and a value", row.has("check"), str(row.keys()))
	if not row.has("check"):
		return
	var ur = EditorInterface.get_editor_undo_redo()
	var hist = ur.get_history_undo_redo(ur.get_object_history_id(u))
	var before: String = the_file_text(target_file)
	var v0: int = hist.get_version()
	# The switch: the declaration is commented out in the sheet, one undo step, undo puts it back.
	row["check"].button_pressed = false
	await frames(10)
	var after: String = the_file_text(target_file)
	check("switching a declaration off comments it out in its sheet", after != before and after.contains("/* " + target_prop), after.substr(0, 0))
	check("that is one undo step", hist.get_version() == v0 + 1, "%d -> %d" % [v0, hist.get_version()])
	hist.undo()
	await frames(8)
	check("undo puts the declaration back", the_file_text(target_file) == before, "")
	hist.redo()
	await frames(8)
	check("redo switches it off again", the_file_text(target_file) == after)
	hist.undo()
	await frames(8)

	# Typing a value: the list offers words, Down and Enter take one, the sheet has it, one undo step.
	row = style_row(pane, target_selector, target_prop)
	var vf: LineEdit = row["value"]
	vf.grab_focus()
	await frames(3)
	var v1: int = hist.get_version()
	vf.text = "in"
	vf.caret_column = 2
	vf.text_changed.emit("in")
	await frames(3)
	var list: Control = pane.find_child("Suggestions", true, false)
	check("typing in a value opens the list of suggestions", list != null and list.visible, "")
	await shot("styles_suggestions")
	var offered: String = ""
	if list != null:
		for t in list.find_children("*", "Tree", true, false):
			var it2: TreeItem = t.get_root().get_first_child()
			while it2:
				offered += it2.get_text(0) + " "
				it2 = it2.get_next()
	await press(KEY_ENTER)
	await frames(8)
	var changed: String = the_file_text(target_file)
	var first_word: String = offered.split(" ")[0]
	check("Enter takes the first suggestion and writes the declaration", first_word != "" and changed.contains(target_prop + ": " + first_word) and hist.get_version() == v1 + 1, offered.substr(0, 60))
	hist.undo()
	await frames(8)
	check("undo restores the value", the_file_text(target_file) == before)

	# Tab: from the value to the next declaration's name.
	row = style_row(pane, target_selector, target_prop)
	row["value"].grab_focus()
	await frames(3)
	await press(KEY_TAB)
	var focus_text: String = pane.get_focused_field()
	check("Tab goes from a value to the next declaration's name", focus_text.ends_with("| name"), focus_text)
	await press(KEY_TAB)
	check("and from a name to its value", pane.get_focused_field().ends_with("| value"), pane.get_focused_field())
	await press(KEY_TAB, false, false, true)
	check("Shift+Tab goes back", pane.get_focused_field().ends_with("| name"), pane.get_focused_field())
	await press(KEY_ESCAPE)
	check("nothing was written by walking", the_file_text(target_file) == before)
	if OS.get_environment("CMD_LOOK") == "1":
		await run_styles_looks(u, pane)

# The pane (and a list hanging from it) as a picture of its own, for putting beside the dev tools' Styles pane.
func pane_shot(pane: Control, name: String) -> void:
	var dir: String = OS.get_environment("CMD_SHOTS")
	if dir == "":
		return
	await frames(4)
	var rect: Rect2 = find_tabs().get_global_rect()
	var list: Control = pane.find_child("Suggestions", true, false)
	if list != null and list.visible:
		rect = rect.merge(list.get_global_rect())
	var img: Image = base.get_viewport().get_texture().get_image()
	img.get_region(Rect2i(rect.grow(4).intersection(Rect2(Vector2.ZERO, Vector2(img.get_size()))))).save_png(dir.path_join(name + ".png"))

func type_into(field: LineEdit, text: String) -> void:
	field.grab_focus()
	await frames(2)
	field.text = text
	field.caret_column = text.length()
	field.text_changed.emit(text)
	await frames(4)

func run_styles_looks(u: Control, pane: Control) -> void:
	var tabs: TabContainer = find_tabs()
	var item: TreeItem = null
	for it in items():
		if it.get_text(0).begins_with("button.btn"):
			item = it
			break
	if item == null:
		return
	item.select(0)
	await frames(10)
	# The bottom panel is as wide as the window: a rule's file:line link and its closing brace are in view.
	show_styles(u, true)
	await frames(8)
	await pane_shot(pane, "look_styles_overview")
	var row: Dictionary = style_row(pane, ".btn", "font-weight")
	if row.has("name"):
		await type_into(row["name"], "dis")
		await pane_shot(pane, "look_suggest_name")
		await press(KEY_ESCAPE)
		await press(KEY_ESCAPE)
	row = style_row(pane, ".btn", "color")
	if row.has("value"):
		await type_into(row["value"], "var(--")
		await pane_shot(pane, "look_suggest_var")
		await press(KEY_ESCAPE)
		await press(KEY_ESCAPE)
	row = style_row(pane, ".btn", "cursor")
	if row.has("value"):
		await type_into(row["value"], "c")
		await pane_shot(pane, "look_suggest_value")
		await press(KEY_ESCAPE)
		await press(KEY_ESCAPE)
	row = style_row(pane, ".btn", "padding")
	if row.has("check"):
		row["check"].button_pressed = false
		await frames(8)
		await pane_shot(pane, "look_switched_off")
		row = style_row(pane, ".btn", "padding")
		row["check"].button_pressed = true
		await frames(8)

func run_palette_and_settings() -> void:
	var pal = EditorInterface.get_command_palette()
	pal.popup_centered_clamped(Vector2i(640, 520))
	await frames(4)
	for c in pal.find_children("*", "LineEdit", true, false):
		c.text = "html ui"
		c.text_changed.emit("html ui")
		break
	await frames(6)
	var tree: Tree = null
	for c in pal.find_children("*", "Tree", true, false):
		tree = c
	var heading: String = ""
	var rows: int = 0
	if tree and tree.get_root():
		var first: TreeItem = tree.get_root().get_first_child()
		var all_headings: Array = []
		while first:
			all_headings.append("%s (%d)" % [first.get_text(0), first.get_child_count()])
			if heading == "" or first.get_text(0) == "HTML UI":
				heading = first.get_text(0)
				rows = first.get_child_count()
			first = first.get_next()
		log_("palette headings: " + str(all_headings) + " trees found " + str(pal.find_children("*", "Tree", true, false).size()))
	check("the command palette groups the screen's commands under HTML UI", heading == "HTML UI", "heading '%s', %d rows" % [heading, rows])
	await shot("palette")
	pal.hide()
	await frames(4)
	# Editor Settings > Shortcuts.
	var opened: bool = false
	for pm in base.find_children("*", "PopupMenu", true, false):
		for i in pm.item_count:
			if pm.get_item_text(i).begins_with("Editor Settings"):
				pm.id_pressed.emit(pm.get_item_id(i))
				opened = true
				break
		if opened:
			break
	await frames(10)
	var found_tab: bool = false
	for tc in base.find_children("*", "TabContainer", true, false):
		for i in tc.get_tab_count():
			if tc.get_tab_title(i) == "Shortcuts" and tc.is_visible_in_tree():
				tc.current_tab = i
				found_tab = true
	await frames(6)
	check("Editor Settings has a Shortcuts tab", found_tab)
	var section: String = ""
	var shortcuts_tree: Tree = null
	var c: TreeItem = null
	for t in base.find_children("*", "Tree", true, false):
		if not (t.is_visible_in_tree() and t.get_root()):
			continue
		c = t.get_root().get_first_child()
		while c:
			if c.get_text(0) == "HTML UI":
				shortcuts_tree = t
				section = c.get_text(0)
			c = c.get_next()
	if shortcuts_tree:
		c = shortcuts_tree.get_root().get_first_child()
		while c:
			c.collapsed = c.get_text(0) != "HTML UI" # So the screenshot shows the section.
			c = c.get_next()
		await frames(3)
		c = shortcuts_tree.get_root().get_first_child()
		while c and c.get_text(0) != "HTML UI":
			c = c.get_next()
		shortcuts_tree.scroll_to_item(c, true)
		await frames(3)
	check("Editor Settings > Shortcuts lists the section as HTML UI", section == "HTML UI", section)
	# The twelve "Add <tag> Inside Selection" rows are not in the list: one command, "Add Element Inside Selection...", asks which.
	var add_rows: Array = []
	if shortcuts_tree:
		var sec: TreeItem = shortcuts_tree.get_root().get_first_child()
		while sec and sec.get_text(0) != "HTML UI":
			sec = sec.get_next()
		var row: TreeItem = sec.get_first_child() if sec else null
		while row:
			if row.get_text(0).begins_with("Add "):
				add_rows.append(row.get_text(0))
			row = row.get_next()
	check("Shortcuts has one Add Element command, not one for each element", add_rows == ["Add Element Inside Selection...", "Add Class..."] or add_rows == ["Add Class...", "Add Element Inside Selection..."], str(add_rows))
	await shot("shortcuts")

# The editor's first hour (task 648). A real drag: starts it on a control, moves over the target and lets go, as a drag from the
# FileSystem dock does from that point on.
func drop_on(source: Control, data: Dictionary, at: Vector2) -> void:
	var viewport: Viewport = source.get_viewport()
	source.force_drag(data, null)
	var motion := InputEventMouseMotion.new()
	motion.position = at
	motion.global_position = at
	viewport.push_input(motion)
	await frames(2)
	if OS.get_environment("CMD_DEBUG") != "":
		log_("drag over %s" % [viewport.gui_get_hovered_control()])
	var release := InputEventMouseButton.new()
	release.button_index = MOUSE_BUTTON_LEFT
	release.pressed = false
	release.position = at
	release.global_position = at
	viewport.push_input(release)
	await frames(4)

func files_data(paths: Array) -> Dictionary:
	return {"type": "files", "files": PackedStringArray(paths), "from": null}

# The empty screen's Create button, with an HtmlView that has no page selected in a scene.
func run_first_hour_create() -> void:
	EditorInterface.set_main_screen_editor("UI")
	await frames(15)
	var u: Control = ui()
	var button: Button = null
	for b in u.find_children("*", "Button", true, false):
		if b.text == "Create HTML Page...":
			button = b
	check("the empty screen has a Create HTML Page button", button != null and button.is_visible_in_tree())
	await shot("first_hour_empty")
	if button == null:
		return
	var root: Node = ClassDB.instantiate("HtmlView")
	root.name = "FirstHourHud"
	var packed := PackedScene.new()
	packed.pack(root)
	ResourceSaver.save(packed, "res://first_hour_hud.tscn")
	root.free()
	EditorInterface.open_scene_from_path("res://first_hour_hud.tscn")
	await frames(20)
	var view: Node = EditorInterface.get_edited_scene_root()
	check("a scene with an HtmlView and no page is open", view != null and view.get_class() == "HtmlView" and view.get("document") == null)
	if view == null:
		return
	EditorInterface.get_selection().clear()
	EditorInterface.get_selection().add_node(view)
	await frames(5)
	button.pressed.emit()
	await frames(10)
	var dialog: Object = null
	for c in u.get_children():
		if c.get_class() == "EditorFileDialog":
			dialog = c
	check("the button asks where to save, suggesting the scene's folder and the node's name", dialog != null and dialog.get("current_path") == "res://first_hour_hud.html", str(dialog.get("current_path")) if dialog != null else "no dialog")
	if dialog == null:
		return
	dialog.hide()
	dialog.file_selected.emit("res://first_hour_hud.html")
	await frames(15)
	check("Create writes the page and its style sheet", FileAccess.file_exists("res://first_hour_hud.html") and FileAccess.file_exists("res://first_hour_hud.css"))
	var doc: Resource = view.get("document")
	check("the HtmlView shows the new page", doc != null and doc.resource_path == "res://first_hour_hud.html", str(doc))
	check("the screen opened it and the button is gone", not button.is_visible_in_tree() and page_source().contains("<h1>FirstHourHud</h1>"))

# Files dragged onto the page, and Copy, Cut and Paste in the element tree.
func run_first_hour_edit(u: Control) -> void:
	var sheet := FileAccess.open("res://css/first_hour.css", FileAccess.WRITE)
	sheet.store_string("body { margin: 0 }\n")
	sheet = null
	await press(KEY_D, true, true)
	if u.get_designer_state()["active"] == true:
		await press(KEY_D, true, true) # Design off: the drop must turn it on.
	var view: Control = u.find_children("*", "HtmlView", true, false)[0]
	var vr: Rect2 = view.get_global_rect()
	var at: Vector2 = vr.position + vr.size * Vector2(0.5, 0.4)
	var art := Image.create(96, 96, false, Image.FORMAT_RGBA8)
	art.fill(Color(0.95, 0.55, 0.15))
	art.save_png("res://first_hour_art.png")
	await drop_on(view, files_data(["res://first_hour_art.png"]), at)
	check("an image dragged from the FileSystem dock onto the page makes an img", page_source().contains("<img src=\"res://first_hour_art.png\" alt=\"first_hour_art\">"))
	check("the drop turned Design on", u.get_designer_state()["active"] == true)
	await drop_on(view, files_data(["res://css/first_hour.css"]), at)
	check("a style sheet dragged onto the page is linked in the head", page_source().contains("<link rel=\"stylesheet\" href=\"../css/first_hour.css\">"))
	var linked: String = page_source()
	await drop_on(view, files_data(["res://css/first_hour.css"]), at)
	check("the same sheet dropped again is linked once", page_source() == linked)
	await shot("first_hour_drop")
	await press(KEY_D, true, true) # Design off again.
	# Copy, Paste, Cut with the keys in the element tree.
	var tree: Tree = find_dom_tree()
	var picked: TreeItem = await select_item("button")
	check("an element is picked for Copy", picked != null)
	if picked == null:
		return
	var before: int = items().size()
	tree.grab_focus()
	await frames(2)
	await press(KEY_C, true)
	check("Ctrl+C writes nothing", items().size() == before)
	await press(KEY_V, true)
	check("Ctrl+V in the element tree pastes a copy", items().size() == before + 1, "%d -> %d" % [before, items().size()])
	await press(KEY_X, true)
	check("Ctrl+X cuts the selected element", items().size() == before, "%d -> %d" % [before, items().size()])
	await press(KEY_V, true)
	check("Ctrl+V puts the cut element back", items().size() == before + 1, "%d -> %d" % [before, items().size()])

# A .html dragged into the 2D editor makes an HtmlView with that page.
func run_first_hour_2d() -> void:
	var page := FileAccess.open("res://first_hour_dropped.html", FileAccess.WRITE)
	page.store_string("<h1>Dropped</h1>\n")
	page = null
	EditorInterface.get_resource_filesystem().update_file("res://first_hour_dropped.html")
	var root: Node = EditorInterface.get_edited_scene_root()
	if root == null:
		check("a scene is open for the 2D drop", false)
		return
	EditorInterface.set_main_screen_editor("2D")
	await frames(15)
	EditorInterface.get_selection().clear()
	EditorInterface.get_selection().add_node(root)
	var viewports: Array = base.find_children("*", "CanvasItemEditorViewport", true, false)
	check("the 2D editor's viewport is found", viewports.size() > 0)
	if viewports.is_empty():
		return
	var vp: Control = viewports[0]
	var kids: int = root.get_child_count()
	var center: Vector2 = vp.get_global_rect().get_center()
	await drop_on(EditorInterface.get_file_system_dock(), files_data(["res://first_hour_dropped.html"]), center)
	if OS.get_environment("CMD_DEBUG") != "":
		log_("2d drop: root %s %d children, viewport rect %s, hovered %s, type %s" % [root.get_class(), root.get_child_count(), vp.get_global_rect(), vp.get_viewport().gui_get_hovered_control(), ResourceLoader.get_resource_type("res://first_hour_dropped.html") if ResourceLoader.has_method("get_resource_type") else "?"])
	var made: Node = root.get_child(kids) if root.get_child_count() > kids else null
	check("a .html dropped into the 2D editor makes an HtmlView", made != null and made.get_class() == "HtmlView", str(made))
	if made != null:
		var doc: Resource = made.get("document")
		check("it shows the dropped page", doc != null and doc.resource_path == "res://first_hour_dropped.html", str(doc))
		check("it is named after the page", made.name == "FirstHourDropped" or made.name == "first_hour_dropped", str(made.name))
	EditorInterface.set_main_screen_editor("UI")
	await frames(10)

# Layout presets (task 649): one click pins the selection like Control's anchor presets, written as CSS a person would write.
func run_layout_presets(u: Control) -> void:
	if u.get_designer_state()["active"] != true:
		await press(KEY_D, true, true)
	var ur = EditorInterface.get_editor_undo_redo()
	var hist = ur.get_history_undo_redo(ur.get_object_history_id(u))
	var all_css := func() -> String:
		return the_file_text("res://css/theme.css") + "\n" + the_file_text("res://screens/options.css")
	var css0: String = all_css.call()
	var added := func(now: String) -> String:
		var out := ""
		for line in now.split("\n"):
			if not css0.contains(line):
				out += line + " | "
		return out
	var page0: String = page_source()
	var v0: int = hist.get_version()
	# A flex item that has a class: its class's rule gets the margin and align-self, the page is untouched.
	var picked: TreeItem = await select_item("div.label")
	check("a flex item is picked for a layout preset", picked != null)
	if picked == null:
		return
	var why: Variant = u.get_command_unavailable("html_ui/layout_preset_2")
	check("the preset commands are there and enabled with an element selected", str(why) == "", str(why))
	check("Pin to Top Right runs", u.run_command("html_ui/layout_preset_2"))
	await frames(10)
	var css1: String = all_css.call()
	check("a flex item is pinned with auto margin and align-self in the rule of its class", css1.contains(".label") and css1.contains("margin-left: auto") and css1.contains("align-self: flex-start"), added.call(css1))
	check("the page text is untouched (no style attribute, no new class)", page_source() == page0)
	check("one undo step with a name that says what it did", hist.get_version() == v0 + 1 and hist.get_current_action_name().begins_with("Layout: Top Right"), "%d -> %d '%s'" % [v0, hist.get_version(), hist.get_current_action_name()])
	await shot("layout_flex_item")
	hist.undo()
	await frames(8)
	check("undo takes it back byte for byte", all_css.call() == css0 and page_source() == page0)
	# A block child: pinned with position and insets in the rule of its class, and its parent is made the thing it pins to.
	var note: TreeItem = await select_item("p.muted")
	check("a block child is picked", note != null)
	var fill_ok: bool = u.run_command("html_ui/layout_preset_15")
	await frames(10)
	var css2: String = all_css.call()
	check("Fill Parent writes position and inset 0 to the rule of the element's class", fill_ok and css2.contains(".muted") and css2.contains("position: absolute") and css2.contains("inset: 0"), added.call(css2))
	check("its parent is made position: relative, so it pins to the parent and not the page", css2.contains("position: relative"), added.call(css2))
	await shot("layout_fill")
	hist.undo()
	await frames(8)
	check("undo takes Fill Parent back", all_css.call() == css0 and page_source() == page0)
	# Container presets on the row.
	var row: TreeItem = await select_item("div.row")
	check("a container is picked", row != null)
	check("Make It a Grid of 3 Columns runs", u.run_command("html_ui/container_preset_4"))
	await frames(10)
	var css3: String = all_css.call()
	check("a grid of three is display: grid and repeat(3, 1fr)", css3.contains("display: grid") and css3.contains("repeat(3, 1fr)"), added.call(css3))
	await shot("layout_grid")
	hist.undo()
	await frames(8)
	check("undo takes the grid back", all_css.call() == css0)
	# An element with no id and no class: it is given a class and the rule goes in the sheet, not a style attribute.
	var bare: TreeItem = await select_item("h2")
	check("an element with no name is picked", bare != null)
	if bare != null:
		u.run_command("html_ui/layout_preset_5")
		await frames(10)
		var css4: String = all_css.call()
		check("it gets a class and a rule in the sheet, centred with auto margins and fit-content, no translate", page_source().contains("class=\"h2-1\"") and css4.contains(".h2-1") and css4.contains("margin-left: auto") and css4.contains("width: fit-content") and not css4.contains("translate: -50%"), added.call(css4))
		check("and no style attribute", not page_source().contains("style=\"position"))
		await shot("layout_named")
		hist.undo()
		await frames(8)
	check("the page and the sheets are as they were at the end", all_css.call() == css0 and page_source() == page0)

# Extract a component from the selection (task 649): files, page, sheets and the registry as one undo step.
func run_extract_component(u: Control) -> void:
	var ur = EditorInterface.get_editor_undo_redo()
	var hist = ur.get_history_undo_redo(ur.get_object_history_id(u))
	var theme0: String = the_file_text("res://css/theme.css")
	var options0: String = the_file_text("res://screens/options.css")
	var page0: String = page_source()
	var v0: int = hist.get_version()
	var head: TreeItem = await select_item("header.screen-head")
	check("an element is picked to extract", head != null)
	if head == null:
		return
	check("the name suggested is made from its class", u.get_extract_suggestion() == "my-screen-head", u.get_extract_suggestion())
	check("two words of a name, no hyphen: refused with a reason", u.extract_component("screenhead") != OK and not FileAccess.file_exists("res://components/screenhead.html"))
	var err: int = u.extract_component("my-screen-head")
	await frames(12)
	check("Extract Component runs", err == OK, str(err))
	check("it writes the template, the sheet and the script into the component folder", FileAccess.file_exists("res://components/my-screen-head.html") and FileAccess.file_exists("res://components/my-screen-head.css") and FileAccess.file_exists("res://components/my-screen-head.gd"))
	var template: String = the_file_text("res://components/my-screen-head.html")
	check("the template links its sheet and holds the markup as written", template.begins_with("<link rel=\"stylesheet\" href=\"my-screen-head.css\">") and template.contains("<header class=\"screen-head\">") and template.contains("_on_back"), template.substr(0, 120))
	check("the sheet has the rules only the element uses", the_file_text("res://components/my-screen-head.css").contains(".screen-head"))
	check("the stub is a component script with the handler", the_file_text("res://components/my-screen-head.gd").begins_with("extends HtmlComponent") and the_file_text("res://components/my-screen-head.gd").contains("func _on_back("))
	check("the page has the tag where the element was", page_source().contains("<my-screen-head></my-screen-head>") and not page_source().contains("<header class=\"screen-head\">"))
	check("the theme sheet other pages link is left as it was", the_file_text("res://css/theme.css") == theme0)
	check("it is one undo step", hist.get_version() == v0 + 1 and hist.get_current_action_name() == "Extract Component", "%d -> %d '%s'" % [v0, hist.get_version(), hist.get_current_action_name()])
	check("the tag is a registered component and the page draws it", HtmlView.get_registered_components().has("my-screen-head"))
	await shot("extract_component")
	hist.undo()
	await frames(10)
	check("undo puts the page and the sheets back and takes the files away", page_source() == page0 and the_file_text("res://screens/options.css") == options0 and not FileAccess.file_exists("res://components/my-screen-head.html") and not FileAccess.file_exists("res://components/my-screen-head.css") and not FileAccess.file_exists("res://components/my-screen-head.gd"))
	hist.redo()
	await frames(10)
	check("redo makes them again", page_source().contains("<my-screen-head></my-screen-head>") and FileAccess.file_exists("res://components/my-screen-head.html"))
	hist.undo()
	await frames(10)
	check("and undo again leaves the project as it was", page_source() == page0 and not FileAccess.file_exists("res://components/my-screen-head.gd"))

# The token editor (task 649).
func run_tokens(u: Control) -> void:
	var ur = EditorInterface.get_editor_undo_redo()
	var hist = ur.get_history_undo_redo(ur.get_object_history_id(u))
	var theme0: String = the_file_text("res://css/theme.css")
	var pane: Control = u.get_tokens_pane()
	check("the Tokens tab is there", pane != null and find_tabs().get_tab_title(find_tabs().get_tab_count() - 1) == "Tokens")
	if pane == null:
		return
	u.run_command("html_ui/show_tokens")
	await frames(8)
	var rows: Array = pane.describe()
	var by_name := {}
	for r in rows:
		by_name[r["selector"] + " " + r["name"]] = r
	check("the :root tokens of the linked sheet are listed", rows.size() >= 8 and by_name.has(":root --ink") and by_name.has(":root --radius"), str(rows.size()))
	check("a colour has a colour picker, a size a number field", by_name[":root --ink"]["editor"] == "ColorPickerButton" and by_name[":root --ink"]["kind"] == "Colours" and by_name[":root --radius"]["editor"] == "SpinBox" and by_name[":root --radius"]["kind"] == "Sizes and numbers", str(by_name.get(":root --radius")))
	await shot("tokens_pane")
	var view: Control = u.find_children("*", "HtmlView", true, false)[0]
	var title_color := func() -> String:
		return view.get_element_by_id("title").get_computed_style("color")
	var color_before: String = title_color.call()
	var v0: int = hist.get_version()
	check("a colour pick is written into the sheet as a patch of the value", pane.test_edit(":root", "--ink", Color("#ff8800")))
	await frames(10)
	var theme1: String = the_file_text("res://css/theme.css")
	check("only that value changed in the file", theme1 == theme0.replace("--ink: #eaf0ff;", "--ink: #ff8800;") and theme1 != theme0, "%d bytes vs %d" % [theme1.length(), theme0.length()])
	check("one undo step, named for the token", hist.get_version() == v0 + 1 and hist.get_current_action_name() == "Set --ink", hist.get_current_action_name())
	check("the page drew it: the title is orange now", title_color.call() != color_before and title_color.call().contains("255"), title_color.call())
	check("a number is written with its unit", pane.test_edit(":root", "--radius", 1.25))
	await frames(10)
	check("--radius is 1.25rem", the_file_text("res://css/theme.css").contains("--radius: 1.25rem;"), the_file_text("res://css/theme.css").substr(the_file_text("res://css/theme.css").find("--radius"), 30))
	await shot("tokens_edited")
	hist.undo()
	await frames(6)
	hist.undo()
	await frames(8)
	check("undo puts the sheet back", the_file_text("res://css/theme.css") == theme0)
	check("and the page's colour", title_color.call() == color_before)
	await run_tokens_import(u, hist, title_color)

# Import Design Tokens (task 659): from the command, a Figma-style file into the page's sheet, listed first and undone in one step.
func run_tokens_import(u: Control, hist: UndoRedo, title_color: Callable) -> void:
	var file := FileAccess.open("res://design.tokens.json", FileAccess.WRITE)
	file.store_string('{"ink": {"$type": "color", "$value": {"colorSpace": "srgb", "components": [1, 0.5333333, 0]}}, "brand": {"gap": {"$type": "number", "$value": 12, "$extensions": {"com.figma.scopes": ["GAP"]}}}}')
	file.close()
	var theme0: String = the_file_text("res://css/theme.css")
	var color_before: String = title_color.call()
	var v0: int = hist.get_version()
	u.run_command("html_ui/import_design_tokens")
	await frames(10)
	var dialogs := EditorInterface.get_base_control().find_children("*", "HtmlUITokensImportDialog", true, false)
	check("the command opens the import dialog", dialogs.size() == 1, str(dialogs.size()))
	if dialogs.size() != 1:
		return
	var dialog: ConfirmationDialog = dialogs[0]
	dialog.test_choose(PackedStringArray([ProjectSettings.globalize_path("res://design.tokens.json")]), "res://css/theme.css")
	await frames(4)
	var listed: String = dialog.test_preview()
	check("what would change is listed before anything is written", listed.contains("--ink: #eaf0ff -> #ff8800") and listed.contains("--brand-gap: 12px") and the_file_text("res://css/theme.css") == theme0, listed)
	await shot("tokens_import_dialog")
	dialog.test_import()
	await frames(12)
	var theme1: String = the_file_text("res://css/theme.css")
	check("Import writes the sheet", theme1.contains("--ink: #ff8800;") and theme1.contains("--brand-gap: 12px;"), theme1.substr(0, 200))
	check("as one undo step", hist.get_version() == v0 + 1 and hist.get_current_action_name() == "Import Design Tokens", hist.get_current_action_name())
	check("and the page redraws with it", title_color.call() != color_before, title_color.call())
	hist.undo()
	await frames(8)
	check("undo takes the import out again", the_file_text("res://css/theme.css") == theme0)
	DirAccess.remove_absolute("res://design.tokens.json")

# The looks of task 649, with LOOK=1: the three parts on a tall bottom panel, for the hand-off.
func tall_panel(on: bool) -> void:
	for p in base.find_children("*", "EditorBottomPanel", true, false):
		p.custom_minimum_size = Vector2(0, 520) if on else Vector2.ZERO
	await frames(6)

func menu_button(u: Control, text: String) -> MenuButton:
	for b in u.get_styles_dock().find_children("*", "MenuButton", true, false):
		if b.text == text:
			return b
	return null

func run_looks_649(u: Control) -> void:
	if OS.get_environment("CMD_LOOK") == "":
		return
	await tall_panel(true)
	if u.get_designer_state()["active"] != true:
		await press(KEY_D, true, true)
	u.run_command("html_ui/show_design")
	await frames(6)
	await select_item("button.toggle")
	await shot("look_layout_before")
	var pin: MenuButton = menu_button(u, "Pin to...")
	if pin != null:
		pin.get_popup().popup(Rect2i(Vector2i(pin.get_screen_position()) + Vector2i(0, 28), Vector2i(180, 0)))
		await frames(6)
		await shot("look_layout_menu")
		pin.get_popup().hide()
	u.run_command("html_ui/layout_preset_5")
	await frames(10)
	await shot("look_layout_centred")
	var ur = EditorInterface.get_editor_undo_redo()
	var hist = ur.get_history_undo_redo(ur.get_object_history_id(u))
	hist.undo()
	await frames(6)
	await select_item("div.choices")
	u.run_command("html_ui/container_preset_3")
	await frames(10)
	await shot("look_layout_grid")
	hist.undo()
	await frames(6)
	# Extract: the question, then the result.
	await select_item("header.screen-head")
	u.run_command("html_ui/extract_component")
	await frames(10)
	await shot("look_extract_dialog")
	for d in u.find_children("*", "ConfirmationDialog", true, false):
		d.hide()
	u.extract_component("my-screen-head")
	await frames(14)
	await shot("look_extract_done")
	hist.undo()
	await frames(8)
	# Tokens.
	u.run_command("html_ui/show_tokens")
	await frames(8)
	await shot("look_tokens")
	u.get_tokens_pane().test_edit(":root", "--accent", Color("#4ade80"))
	u.get_tokens_pane().test_edit(":root", "--radius", 1.5)
	await frames(12)
	await shot("look_tokens_edited")
	hist.undo()
	await frames(6)
	hist.undo()
	await frames(6)
	await tall_panel(false)

func _run() -> void:
	await get_tree().create_timer(4.0).timeout
	var page: String = OS.get_environment("CMD_PAGE")
	await run_first_hour_create()
	EditorInterface.edit_resource(load(page))
	EditorInterface.set_main_screen_editor("UI")
	await frames(30)
	var u: Control = ui()
	run_list_checks(u)
	await run_key_checks(u)
	await run_bottom_checks(u)
	await run_dock_checks(u)
	await run_inspector_checks(u)
	await run_styles_checks(u)
	await run_menu_checks(u)
	await run_first_hour_edit(u)
	await run_layout_presets(u)
	await run_extract_component(u)
	await run_tokens(u)
	await run_looks_649(u)
	await run_first_hour_2d()
	await run_palette_and_settings()
	log_("SUMMARY %d passed, %d failed" % [passes, failures])
	get_tree().quit(failures)
