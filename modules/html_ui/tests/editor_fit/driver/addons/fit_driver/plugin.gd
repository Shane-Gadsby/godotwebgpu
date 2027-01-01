@tool
extends EditorPlugin

# Opens pages in the UI screen of a real, windowed editor at several window sizes and checks the screen always fits the room it is given
# (tests/editor_fit/README in run.sh), that the page has the whole screen (Source and the cascade are tabs of the bottom panel, task 733),
# and that every tab shows its page. FIT_TEST=1 runs the checks and quits with the number that failed. FIT_SIZES is a comma list of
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

# The cascade's tabs are in the Styles dock of the bottom panel (task 733), not inside the UI screen.
func find_tabs() -> TabContainer:
	if not ui().has_method("get_tabs"):
		# A build from before task 733 (the checks below then say what is missing): the tabs are inside the screen.
		for c in ui().find_children("*", "TabContainer", true, false):
			if c.get_tab_count() >= 8:
				return c
		return null
	return ui().get_tabs()

# Source and the cascade are docks of the bottom panel since task 733; before it these do nothing.
func show_source(on: bool) -> void:
	if ui().has_method("show_source"):
		ui().show_source(on)

func show_styles(on: bool) -> void:
	if ui().has_method("show_styles"):
		ui().show_styles(on)

# The element tree is in a dock below Scene (task 730), not inside the UI screen.
func find_dom_tree() -> Tree:
	return ui().get_dom_tree()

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

# The page view's size at this window size (the numbers task 733 reports before and after): the scroll area the page is drawn in.
func page_size(label: String) -> Rect2:
	var r: Rect2 = ui().get_preview_state()["preview_rect"]
	log_("PAGE %s page view %dx%d of a %dx%d window (%d%% of the window's area)" % [label, r.size.x, r.size.y, get_window().size.x, get_window().size.y, roundi(100.0 * r.get_area() / (get_window().size.x * get_window().size.y))])
	return r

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

# Every tab of the cascade shows its page in the Styles dock of the bottom panel, and the dock keeps one size across its tabs.
func tab_pages(label: String) -> void:
	show_styles(true)
	await frames(4)
	var t := find_tabs()
	var sizes: Array = []
	var empty: Array = []
	var cur := t.current_tab
	for i in t.get_tab_count():
		if t.is_tab_hidden(i):
			continue
		t.current_tab = i
		await frames(3)
		sizes.append(Vector2i(t.size))
		# The page is shown: it is visible and has room (a page the scroll container hid would leave the tab blank).
		var page: Control = t.get_tab_control(i).get_child(0, false)
		if not page.is_visible_in_tree() or page.size.x < 40 or page.size.y < 40:
			empty.append("%s %s" % [t.get_tab_title(i), page.size])
	check(label + " every tab shows its page", empty.is_empty(), str(empty))
	t.current_tab = cur
	await frames(3)
	var same := true
	for sz in sizes:
		same = same and sz == sizes[0]
	check(label + " the Styles dock keeps one size across its tabs", same, str(sizes))
	var f := fits()
	check(label + " fits after visiting every tab", f["ok"], f["text"])
	show_styles(false)
	await frames(4)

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

# The page has the screen: its size with the bottom panel closed, with Source open and with Styles open, at this window size. The page is the
# whole width under the toolbar whatever is open below it; opening a tab takes height and never width.
func page_has_the_screen(label: String) -> void:
	var u := ui()
	show_source(false)
	show_styles(false)
	await frames(8)
	var screen := u.get_global_rect()
	var closed := page_size(label + " bottom panel closed")
	check(label + " the page is the whole width of the screen", closed.size.x >= screen.size.x - 2, "page %s screen %s" % [closed, screen])
	check(label + " the page has all the height under the toolbar and over the status line", closed.size.y >= screen.size.y - 110, "page %s screen %s" % [closed, screen])
	check(label + " nothing is beside or under the page but the toolbar and the status line", u.has_method("get_tabs") and find_tabs().get_parent().get_parent() != u and u.get_source_dock().get_parent() != u)
	show_source(true)
	await frames(8)
	var with_source := page_size(label + " Source open")
	check(label + " opening Source keeps the page's width", absf(with_source.size.x - closed.size.x) <= 1.0, "%s -> %s" % [closed, with_source])
	var f := fits()
	check(label + " fits with Source open", f["ok"], f["text"])
	show_styles(true)
	await frames(8)
	var with_styles := page_size(label + " Styles open")
	check(label + " opening Styles keeps the page's width", absf(with_styles.size.x - closed.size.x) <= 1.0, "%s -> %s" % [closed, with_styles])
	check(label + " the page keeps at least 160 px of height with Styles open", with_styles.size.y >= 160, "%s" % with_styles)
	f = fits()
	check(label + " fits with Styles open", f["ok"], f["text"])
	await shot("%s_styles_open" % label.replace(" ", "_"))
	show_source(true)
	await frames(6)
	await shot("%s_source_open" % label.replace(" ", "_"))
	show_source(false)
	await frames(6)

# Godot's layout memory is what keeps the docks: closed and opened again, or floated and put back, each is where it was.
func docks_are_remembered() -> void:
	var u := ui()
	if not u.has_method("get_source_dock"):
		check("Source and Styles are docks of the bottom panel", false, "this build has them inside the UI screen")
		return
	var src: Control = u.get_source_dock()
	var panel: Node = src.get_parent()
	check("Source and Styles are in the bottom panel by default", panel is TabContainer and u.get_styles_dock().get_parent() == panel, panel.get_class())
	src.close()
	await frames(4)
	src.make_visible()
	await frames(6)
	check("a Source dock closed and opened again is in the bottom panel", src.get_parent() == panel and src.is_visible_in_tree())
	check("Float Source runs", u.run_command("html_ui/source_beside_preview"))
	await frames(8)
	check("Source floats beside the page", u.is_source_floating())
	var f := fits()
	check("the screen fits with Source floating", f["ok"], f["text"])
	u.run_command("html_ui/source_beside_preview")
	await frames(8)
	check("Source is put back in the bottom panel", not u.is_source_floating() and src.get_parent() == panel)
	show_source(false)
	await frames(4)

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
			page_size(label + " nothing selected")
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
			await tab_pages(label)
			await page_has_the_screen(label)
			await select_matching("button.toggle")
			await shot("%s_%s_1" % [page.get_file().get_basename(), s])
	await docks_are_remembered()
	log_("SUMMARY %d passed, %d failed" % [passes, failures])
	get_tree().quit(failures)
