@tool
extends EditorPlugin

# Opens pages in the UI screen of a real, windowed editor at several window sizes and checks the screen always fits the room it is given
# (tests/editor_fit/README in run.sh). FIT_TEST=1 runs the checks and quits with the number that failed. FIT_SIZES is a comma list of
# WxH the window is set to in turn (the first is the size it starts at), FIT_PAGES a comma list of res:// pages, FIT_SHOTS a folder for
# screenshots. Lines: "[FIT-TEST] PASS|FAIL <name> <detail>".

var base: Control
var failures := 0
var passes := 0

func _enter_tree() -> void:
	base = EditorInterface.get_base_control()
	if OS.get_environment("FIT_TEST") == "1":
		_run.call_deferred()

func log_(m: String) -> void:
	print("[FIT-TEST] ", m)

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
	var a := base.find_children("*", "HtmlUIEditor", true, false)
	return a[0] if a.size() > 0 else null

func find_tabs() -> TabContainer:
	for c in ui().find_children("*", "TabContainer", true, false):
		if c.get_tab_count() >= 8:
			return c
	return null

func find_dom_tree() -> Tree:
	for c in ui().find_children("*", "Tree", true, false):
		var p := c.get_parent()
		if p and p.get_child_count() > 1 and p.get_child(0) is Label and (p.get_child(0) as Label).text == "DOM":
			return c
	return null

func shot(name: String) -> void:
	var dir := OS.get_environment("FIT_SHOTS")
	if dir == "":
		return
	await frames(4)
	base.get_viewport().get_texture().get_image().save_png(dir.path_join(name + ".png"))

func set_window(size: Vector2i) -> void:
	var w := get_window()
	w.size = size
	w.position = Vector2i.ZERO
	await frames(10)

# True when the screen is no larger than its slot, asks for no more than it has, and nothing of the editor is pushed past the window.
func fits() -> Dictionary:
	var u := ui()
	var slot := u.get_parent() as Control
	var win := Vector2(get_window().size)
	var min := u.get_combined_minimum_size()
	var rect := u.get_global_rect()
	var problems: Array = []
	if min.x > slot.size.x + 0.5:
		problems.append("min width %d > slot %d" % [min.x, slot.size.x])
	if min.y > slot.size.y + 0.5:
		problems.append("min height %d > slot %d" % [min.y, slot.size.y])
	if rect.end.x > win.x + 0.5 or rect.end.y > win.y + 0.5:
		problems.append("screen ends at %d,%d in a %dx%d window" % [rect.end.x, rect.end.y, win.x, win.y])
	if base.size.x > win.x + 0.5 or base.size.y > win.y + 0.5:
		problems.append("editor is %dx%d in a %dx%d window" % [base.size.x, base.size.y, win.x, win.y])
	return {"ok": problems.is_empty(), "text": "; ".join(problems) if not problems.is_empty() else "min %dx%d slot %dx%d" % [min.x, min.y, slot.size.x, slot.size.y]}

func walk(item: TreeItem, out: Array) -> void:
	while item:
		out.append(item)
		walk(item.get_first_child(), out)
		item = item.get_next()

func open(path: String) -> void:
	EditorInterface.edit_resource(load(path))
	EditorInterface.set_main_screen_editor("UI")
	await frames(30)

# Selects every element of the open page, one after the other, and checks the fit after each; the widest the screen ever asked for.
func select_matching(text: String) -> void:
	var tree := find_dom_tree()
	var items: Array = []
	walk(tree.get_root().get_first_child(), items)
	for it in items:
		if it.get_text(0).begins_with(text):
			it.select(0)
			break
	find_tabs().current_tab = 0
	await frames(4)

func select_all(label: String) -> void:
	var tree := find_dom_tree()
	if tree == null:
		check(label + " dom tree", false, "no DOM tree found")
		return
	var items: Array = []
	walk(tree.get_root().get_first_child(), items)
	var bad := 0
	var first_bad := ""
	var widest := 0.0
	for it in items:
		it.select(0)
		await frames(3)
		var f := fits()
		widest = maxf(widest, ui().get_combined_minimum_size().x)
		if not f["ok"]:
			bad += 1
			if first_bad == "":
				first_bad = "%s: %s" % [it.get_text(0), f["text"]]
	check(label + " fits with every element selected", bad == 0, "%d elements, %d did not fit, widest min %d%s" % [items.size(), bad, widest, ("; first: " + first_bad) if bad > 0 else ""])

# The right panel keeps one width across its tabs.
func tab_widths(label: String) -> void:
	var t := find_tabs()
	var widths: Array = []
	var empty: Array = []
	var cur := t.current_tab
	for i in t.get_tab_count():
		t.current_tab = i
		await frames(3)
		widths.append(int(t.size.x))
		# The page is shown: it is visible and has room (a page the scroll container hid would leave the tab blank).
		var page: Control = t.get_tab_control(i).get_child(0, false)
		if not page.is_visible_in_tree() or page.size.x < 40 or page.size.y < 40:
			empty.append("%s %s" % [t.get_tab_title(i), page.size])
	check(label + " every tab shows its page", empty.is_empty(), str(empty))
	t.current_tab = cur
	await frames(3)
	var lo: int = widths.min()
	var hi: int = widths.max()
	check(label + " right panel keeps one width across tabs", hi - lo <= 1, str(widths))
	var f := fits()
	check(label + " fits after visiting every tab", f["ok"], f["text"])

# Debugging aid (FIT_DUMP=1): the controls under a node that ask for at least 250 px, deepest last.
func mins(root: Node, depth := 0, max_depth := 9) -> String:
	var out := ""
	if root is Control and root.is_visible_in_tree():
		var m: Vector2 = root.get_combined_minimum_size()
		if m.x >= 250 or m.y >= 400:
			out += "%s%s %s min=%dx%d size=%dx%d\n" % ["  ".repeat(depth), root.get_class(), root.name, m.x, m.y, root.size.x, root.size.y]
	if depth < max_depth:
		for c in root.get_children(true):
			out += mins(c, depth + 1, max_depth)
	return out

func mouse(pos: Vector2, pressed: bool, motion := false) -> void:
	var ev: InputEvent
	if motion:
		var m := InputEventMouseMotion.new()
		m.position = pos
		m.global_position = pos
		m.button_mask = MOUSE_BUTTON_MASK_LEFT if pressed else 0
		ev = m
	else:
		var b := InputEventMouseButton.new()
		b.position = pos
		b.global_position = pos
		b.button_index = MOUSE_BUTTON_LEFT
		b.pressed = pressed
		b.button_mask = MOUSE_BUTTON_MASK_LEFT if pressed else 0
		ev = b
	Input.parse_input_event(ev)
	await get_tree().process_frame
	await get_tree().process_frame

func panels_split() -> SplitContainer:
	return find_tabs().get_parent() as SplitContainer

# The right panel is dragged wider with the mouse; every tab then has that width, a page opened again has it, and it is the project's.
func splitter_is_remembered(page: String) -> void:
	await set_window(Vector2i(1920, 1080))
	await open(page)
	await select_matching("button.toggle")
	var t := find_tabs()
	var before := t.size.x
	var grab: Control = panels_split().get_drag_area_controls()[0]
	var from := grab.get_global_rect().get_center()
	if OS.get_environment("FIT_DUMP") == "1":
		print("drag from ", from, " offsets ", panels_split().split_offsets, " tabs ", t.get_global_rect())
	await mouse(from, false, true)
	await mouse(from, true)
	await mouse(from + Vector2(-40, 0), true, true)
	if OS.get_environment("FIT_DUMP") == "1":
		print("after -40: offsets ", panels_split().split_offsets, " tabs ", t.get_global_rect(), " pref ", EditorInterface.get_editor_settings().get_project_metadata("html_ui", "panels_width", 0))
	await mouse(from + Vector2(-100, 0), true, true)
	if OS.get_environment("FIT_DUMP") == "1":
		print("after -100: offsets ", panels_split().split_offsets, " tabs ", t.get_global_rect(), " pref ", EditorInterface.get_editor_settings().get_project_metadata("html_ui", "panels_width", 0))
	await mouse(from + Vector2(-100, 0), false)
	await frames(6)
	var after := t.size.x
	check("dragging the splitter makes the right panel wider", absf(after - before - 100.0) <= 2.0, "%d -> %d" % [before, after])
	var stored = EditorInterface.get_editor_settings().get_project_metadata("html_ui", "panels_width", 0)
	check("the dragged width is remembered for the project", absf(float(stored) - after) <= 2.0, "stored %s, panel %d" % [str(stored), after])
	await tab_widths("dragged")
	await open("res://screens/menu.html")
	await select_matching("button")
	await open(page)
	check("the width is the same on another page and back", absf(find_tabs().size.x - after) <= 2.0, "%d" % find_tabs().size.x)
	var f := fits()
	check("the screen still fits with the wider panel", f["ok"], f["text"])
	await shot("dragged_1920x1080")

func _run() -> void:
	await get_tree().create_timer(4.0).timeout
	var sizes := OS.get_environment("FIT_SIZES").split(",", false)
	var pages := OS.get_environment("FIT_PAGES").split(",", false)
	for page in pages:
		await open(page)
		for s in sizes:
			var parts := s.split("x")
			var label := "%s %s" % [page.get_file(), s]
			await set_window(Vector2i(int(parts[0]), int(parts[1])))
			var f := fits()
			check(label + " fits with nothing selected", f["ok"], f["text"])
			if OS.get_environment("FIT_DUMP") == "1":
				print(mins(ui()))
				var tt := find_tabs()
				var titles: Array = []
				for i in tt.get_tab_count():
					titles.append("%s(%s)" % [tt.get_tab_title(i), tt.get_tab_control(i).get_class()])
				print("tabs ", titles, " current ", tt.current_tab)
				var n: Node = ui()
				while n and n is Control:
					print("chain ", n.get_class(), " ", n.name, " rect ", n.get_global_rect(), " min ", n.get_combined_minimum_size())
					n = n.get_parent()
				EditorInterface.set_main_screen_editor("2D")
				await frames(10)
				n = EditorInterface.get_editor_viewport_2d() if false else null
				print("2D screen: ", EditorInterface.get_base_control().find_children("*", "CanvasItemEditor", true, false).map(func(c): return str(c.get_global_rect())))
				EditorInterface.set_main_screen_editor("UI")
				await frames(10)
			await shot("%s_%s_0" % [page.get_file().get_basename(), s])
			await select_all(label)
			await tab_widths(label)
			await select_matching("button.toggle")
			await shot("%s_%s_1" % [page.get_file().get_basename(), s])
	await splitter_is_remembered(pages[0])
	log_("SUMMARY %d passed, %d failed" % [passes, failures])
	get_tree().quit(failures)
