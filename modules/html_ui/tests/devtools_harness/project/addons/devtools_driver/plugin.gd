@tool
extends EditorPlugin

# Drives the debugger tab's Styles and Computed panes in a real editor with a running game (tests/devtools_harness/README.md).
# DEVTOOLS_TEST=1 runs the checks and quits with the number that failed; DEVTOOLS_PACE=<n> slows every step down n times and shows a
# pointer, for the video. Lines: "[DEVTOOLS-TEST] PASS|FAIL <name> <detail>".

var base: Control
var scope: Node
var cursor: ColorRect
var pace := 1.0
var failures := 0
var passes := 0
var project_dir := ""
var original_css := ""
var original_html := ""
var debugger_split: SplitContainer

func _enter_tree() -> void:
	base = EditorInterface.get_base_control()
	if OS.get_environment("DEVTOOLS_TEST") == "1":
		pace = maxf(1.0, float(OS.get_environment("DEVTOOLS_PACE")))
		_run.call_deferred()

# ---- Helpers ----

func log_(m: String) -> void:
	print("[DEVTOOLS-TEST] ", m)

func check(name: String, ok: bool, detail := "") -> void:
	if ok:
		passes += 1
	else:
		failures += 1
	log_("%s %s %s" % ["PASS" if ok else "FAIL", name, detail])

func wait(s: float) -> void:
	await get_tree().create_timer(s * pace).timeout

func wait_for(pred: Callable, timeout := 10.0) -> bool:
	var t := 0.0
	while t < timeout:
		if pred.call():
			return true
		await get_tree().create_timer(0.1).timeout
		t += 0.1
	return pred.call()

func find_all(root: Node, type: String, out: Array) -> void:
	for c in root.get_children(true):
		if c.is_class(type):
			out.append(c)
		find_all(c, type, out)

func find_one(type: String, pred := func(n): return true) -> Node:
	var all: Array = []
	find_all(scope if scope else base, type, all)
	for n in all:
		if n.is_visible_in_tree() and pred.call(n):
			return n
	return null

# A screenshot of the editor window, when SHOTS names a folder (the looks).
func shot(name: String) -> void:
	var dir := OS.get_environment("SHOTS")
	if dir == "":
		return
	await get_tree().process_frame
	await get_tree().process_frame
	base.get_viewport().get_texture().get_image().save_png(dir.path_join(name + ".png"))

func file_text(path: String) -> String:
	return FileAccess.get_file_as_string(path)

func game_state() -> Dictionary:
	var p := "user://state.json"
	if not FileAccess.file_exists(p):
		return {}
	var v = JSON.parse_string(FileAccess.get_file_as_string(p))
	return v if v is Dictionary else {}

func move_to(p: Vector2) -> void:
	if cursor == null:
		return
	var from := cursor.position
	for i in range(1, 9):
		cursor.position = from.lerp(p, float(i) / 8.0)
		await get_tree().create_timer(0.02 * pace).timeout

func touch(c: Control) -> void:
	if cursor and c:
		await move_to(c.get_global_rect().get_center())

func press_key(keycode: Key, ctrl := true, shift := false) -> void:
	base.get_viewport().gui_release_focus()
	await get_tree().process_frame
	for pressed in [true, false]:
		var ev := InputEventKey.new()
		ev.keycode = keycode
		ev.physical_keycode = keycode
		ev.ctrl_pressed = ctrl
		ev.shift_pressed = shift
		ev.pressed = pressed
		Input.parse_input_event(ev)
		await get_tree().process_frame
	await wait(0.8)

func undo() -> void:
	await press_key(KEY_Z)

func redo() -> void:
	await press_key(KEY_Z, true, true)

# ---- The Styles pane, read off its widgets ----

func styles_pane() -> Control:
	return find_one("HtmlUIStylesPane") as Control

# [{selector, inherited, title, rows: [{check, name, value, line}]}] in the order the pane draws them.
func blocks() -> Array:
	var out: Array = []
	var pane := styles_pane()
	if pane == null:
		return out
	var all: Array = []
	find_all(pane, "VBoxContainer", all)
	var parents := {}
	for n in all:
		if n.get_child_count() >= 3 and n.get_child(0) is HSeparator and n.get_child(1) is HBoxContainer:
			parents[n.get_parent()] = true
	for content in parents.keys():
		var title := ""
		for c in content.get_children():
			if c is Label:
				title = c.text
			elif c is VBoxContainer and c.get_child_count() >= 3 and c.get_child(0) is HSeparator:
				var head: Control = c.get_child(1)
				var sel: String = head.get_child(0).text
				var rows: Array = []
				for line in c.get_child(2).get_children():
					var fields: Array = []
					for f in line.get_children():
						if f.is_class("HtmlUIStyleField"):
							fields.append(f)
					if fields.size() >= 2:
						rows.append({"check": line.get_child(1), "name": fields[0], "value": fields[1], "line": line})
				out.append({"selector": sel, "inherited": title.begins_with("Inherited"), "title": title, "rows": rows})
	return out

func describe_blocks() -> String:
	var out: Array = []
	for b in blocks():
		var names: Array = []
		for r in b["rows"]:
			names.append(r["name"].text)
		out.append("%s%s{%s}" % ["^" if b["inherited"] else "", b["selector"], ",".join(names)])
	return " ".join(out)

func block_of(selector: String, inherited := false) -> Dictionary:
	for b in blocks():
		if b["selector"] == selector and b["inherited"] == inherited:
			return b
	return {}

func row_of(selector: String, prop: String, inherited := false) -> Dictionary:
	for b in blocks():
		if b["selector"] == selector and b["inherited"] == inherited:
			for r in b["rows"]:
				if r["name"].text == prop:
					return r
	return {}

func edit_value(selector: String, prop: String, text: String, inherited := false) -> void:
	var r := row_of(selector, prop, inherited)
	if r.is_empty():
		log_("note: no row %s %s; the pane has %s" % [selector, prop, describe_blocks()])
		return
	await touch(r["value"])
	r["value"].grab_focus()
	r["value"].text = text
	await wait(0.4)
	r["value"].text_submitted.emit(text)
	await wait(1.0)

func toggle(selector: String, prop: String, on: bool, inherited := false) -> void:
	var r := row_of(selector, prop, inherited)
	if r.is_empty():
		log_("note: no row to toggle %s %s" % [selector, prop])
		return
	await touch(r["check"])
	r["check"].button_pressed = on
	await wait(1.0)

# The Styles pane scrolled to its end, where the Inherited sections are.
func scroll_styles_to_end() -> void:
	var pane := styles_pane()
	if pane == null:
		return
	var scrolls: Array = []
	find_all(pane, "ScrollContainer", scrolls)
	for sc in scrolls:
		sc.scroll_vertical = 100000
	await get_tree().process_frame

func status_text() -> String:
	var pane := styles_pane()
	if pane == null:
		return ""
	var last := ""
	for c in pane.get_children():
		if c is Label:
			last = c.text
	return last

# ---- The debugger tab ----

func open_debugger() -> bool:
	var bars: Array = []
	find_all(base, "TabBar", bars)
	for t in bars:
		for i in t.tab_count:
			if t.get_tab_title(i).begins_with("Debugger") and t.is_visible_in_tree():
				var ev := InputEventMouseButton.new()
				var p: Vector2 = t.get_global_rect().position + t.get_tab_rect(i).get_center()
				ev.button_index = MOUSE_BUTTON_LEFT
				ev.position = p
				ev.global_position = p
				for pressed in [true, false]:
					ev.pressed = pressed
					base.get_viewport().push_input(ev, false)
					await get_tree().create_timer(0.06).timeout
	await wait(1.0)
	var tabs: Array = []
	find_all(base, "TabContainer", tabs)
	for t in tabs:
		for i in t.get_tab_count():
			if t.get_tab_title(i) == "HTML UI":
				t.current_tab = i
				scope = t.get_tab_control(i)
				# Give the panes room: the debugger panel is short by default.
				var p: Node = t
				while p:
					if p is SplitContainer and p.vertical:
						p.split_offset = -640
						debugger_split = p
						break
					p = p.get_parent()
				return true
	return false

func dom_item(contains: String) -> TreeItem:
	var trees: Array = []
	find_all(scope, "Tree", trees)
	for tree in trees:
		var item: TreeItem = tree.get_root()
		var found := _search(item, contains)
		if found:
			return found
	return null

func _search(item: TreeItem, contains: String) -> TreeItem:
	if item == null:
		return null
	if item.get_text(0).contains(contains):
		return item
	var c := item.get_first_child()
	while c:
		var f := _search(c, contains)
		if f:
			return f
		c = c.get_next()
	return null

func select_dom(contains: String) -> bool:
	var item := dom_item(contains)
	if item == null:
		return false
	item.select(0)
	return true

func pane_tab(title: String) -> void:
	var tabs: Array = []
	find_all(scope, "TabContainer", tabs)
	for t in tabs:
		for i in t.get_tab_count():
			if t.get_tab_title(i) == title:
				t.current_tab = i
				return

# ---- The run ----

func _run() -> void:
	project_dir = ProjectSettings.globalize_path("res://")
	original_css = file_text("res://theme.css")
	original_html = file_text("res://ui.html")
	DirAccess.remove_absolute(ProjectSettings.globalize_path("user://state.json"))
	if OS.get_environment("DEVTOOLS_PACE") != "":
		cursor = ColorRect.new()
		cursor.size = Vector2(10, 10)
		cursor.color = Color(1, 0.2, 0.2, 0.9)
		cursor.mouse_filter = Control.MOUSE_FILTER_IGNORE
		cursor.z_index = 4000
		cursor.top_level = true
		base.add_child(cursor)
		cursor.position = Vector2(400, 300)
	await get_tree().create_timer(5.0).timeout
	EditorInterface.play_main_scene()
	if not await wait_for(func(): return game_state().has("note_color"), 40.0):
		check("the game runs", false, "no state from the game")
		_finish()
		return
	log_("GAME_UP")
	await wait(2.0)
	check("the debugger tab opens", await open_debugger())
	await wait(2.0)

	# 1. Select the note: its rule is listed.
	check("the note is in the DOM tree", await wait_for(func(): return dom_item("#note") != null, 15.0))
	select_dom("#note")
	check("the note's rule is in the Styles pane", await wait_for(func(): return not row_of(".note", "color").is_empty(), 10.0))
	check("the game shows limegreen", game_state().get("note_color", "") == "rgb(50, 205, 50)", str(game_state().get("note_color")))
	await wait(1.0)

	# 2. Switch off every declaration of the rule: it stays listed, with what is switched off.
	await toggle(".note", "color", false)
	await toggle(".note", "margin", false)
	await wait(1.0)
	var emptied := block_of(".note")
	check("the emptied rule stays listed", not emptied.is_empty())
	var off := 0
	for r in emptied.get("rows", []):
		off += 0 if r["check"].button_pressed else 1
	check("both declarations are there, switched off", off == 2 and emptied.get("rows", []).size() == 2, str(off))
	check("the file has them commented out", file_text("res://theme.css").contains("/* color: limegreen; */") and file_text("res://theme.css").contains("/* margin: 6px 0; */"))
	check("the game stopped using them", await wait_for(func(): return game_state().get("note_color", "") != "rgb(50, 205, 50)", 5.0))
	await wait(1.0)
	await shot("debugger_emptied_rule")

	# 3. Undo and redo through the editor's own undo manager (Ctrl+Z, Ctrl+Shift+Z).
	await undo()
	check("undo brings the margin back in the file", file_text("res://theme.css").contains("\tmargin: 6px 0;") and file_text("res://theme.css").contains("/* color: limegreen; */"))
	await undo()
	check("a second undo gives the file back as it was", file_text("res://theme.css") == original_css)
	check("and the game shows limegreen again", await wait_for(func(): return game_state().get("note_color", "") == "rgb(50, 205, 50)", 5.0))
	await wait(1.0)
	await redo()
	await redo()
	check("redo switches both off again", file_text("res://theme.css").contains("/* color: limegreen; */") and file_text("res://theme.css").contains("/* margin: 6px 0; */"))
	check("and the game follows", await wait_for(func(): return game_state().get("note_color", "") != "rgb(50, 205, 50)", 5.0))
	await undo()
	await undo()
	check("undo again restores the file", file_text("res://theme.css") == original_css)
	await wait(1.0)

	# 4. The panel's style attribute, edited from the Inherited section of the hint.
	select_dom("#hint")
	check("the hint lists the panel's style attribute under Inherited", await wait_for(func(): return not row_of("element.style", "color", true).is_empty(), 10.0))
	check("the hint is gold", game_state().get("hint_color", "") == "rgb(255, 215, 0)", str(game_state().get("hint_color")))
	await wait(1.0)
	await edit_value("element.style", "color", "hotpink", true)
	check("the file has the panel's new colour", file_text("res://ui.html").contains("color: hotpink; margin: 40px;"))
	check("the game's hint is pink", await wait_for(func(): return game_state().get("hint_color", "") == "rgb(255, 105, 180)", 5.0), str(game_state().get("hint_color")))
	await wait(1.0)
	await scroll_styles_to_end()
	await wait(0.5)
	await shot("debugger_inherited_edit")
	await undo()
	check("undo puts the attribute back in the file", file_text("res://ui.html") == original_html)
	check("and in the game", await wait_for(func(): return game_state().get("hint_color", "") == "rgb(255, 215, 0)", 5.0))
	await redo()
	check("redo makes it pink again", await wait_for(func(): return game_state().get("hint_color", "") == "rgb(255, 105, 180)", 5.0))
	await undo()
	await wait(1.0)

	# 5. The Computed tab: filter, a property's declarations, and a click on one goes to its rule.
	select_dom("#note")
	await wait_for(func(): return not row_of(".note", "color").is_empty(), 10.0)
	pane_tab("Computed")
	await wait(1.0)
	var cpane := find_one("HtmlUIComputedPane") as Control
	check("the Computed pane is there", cpane != null)
	if cpane:
		var filter := cpane.get_child(0).get_child(0) as LineEdit
		filter.text = "color"
		filter.text_changed.emit("color")
		await wait(0.6)
		var tree: Tree = null
		var trees: Array = []
		find_all(cpane, "Tree", trees)
		tree = trees[0]
		var row: TreeItem = null
		var it := tree.get_root().get_first_child()
		while it:
			if it.get_text(0) == "color":
				row = it
			it = it.get_next()
		check("the filter finds color", row != null)
		if row:
			row.collapsed = false
			await wait(0.8)
			var child := row.get_first_child()
			check("it opens to the declaration that sets it", child != null and child.get_text(0) == ".note", child.get_text(0) if child else "")
			await shot("debugger_computed")
			if child:
				child.select(0)
				tree.item_activated.emit()
				await wait(1.0)
				var tabs: Array = []
				find_all(scope, "TabContainer", tabs)
				var on_styles := false
				for t in tabs:
					if t.get_tab_title(0) == "Styles":
						on_styles = t.current_tab == 0
				check("choosing it goes to the Styles pane", on_styles)
		filter.text = ""
		filter.text_changed.emit("")
	await wait(1.0)

	# 6. The game edits its own copy of the page's <style> sheet; a Styles edit brings it back to the file and says so.
	var cmd := FileAccess.open("user://cmd.txt", FileAccess.WRITE)
	cmd.store_string("drift")
	cmd = null
	check("the game's copy drifts", await wait_for(func(): return game_state().get("hint_line_height", "") == "44px", 5.0))
	select_dom("#note")
	await wait(1.5)
	select_dom("#hint")
	await wait_for(func(): return not row_of(".hint", "font-style").is_empty(), 10.0)
	await wait(1.0)
	await edit_value(".hint", "font-style", "normal")
	check("the file has the edit and none of the game's", file_text("res://ui.html") == original_html.replace("font-style: italic", "font-style: normal"))
	check("the pane says the game's copy was not the file's", status_text().contains("not the file's"), status_text())
	await shot("debugger_drift_notice")
	check("the game has the file's text", await wait_for(func(): return game_state().get("hint_font_style", "") == "normal" and game_state().get("hint_line_height", "") != "44px", 5.0))
	await wait(1.0)
	await undo()
	check("undo gives the file back", file_text("res://ui.html") == original_html)
	check("and the game its own copy back, drift included", await wait_for(func(): return game_state().get("hint_line_height", "") == "44px" and game_state().get("hint_font_style", "") == "italic", 5.0))
	await wait(1.0)
	if OS.get_environment("DEVTOOLS_UI") != "0":
		await _ui_part()
	_finish()

# The same panes on the UI main screen, where the preview is the file.
func _ui_part() -> void:
	EditorInterface.stop_playing_scene()
	await wait(1.5)
	scope = null
	if debugger_split:
		debugger_split.split_offset = 0 # The debugger panel gives the room back to the UI screen.
	EditorInterface.edit_resource(load("res://ui.html"))
	EditorInterface.set_main_screen_editor("UI")
	EditorInterface.distraction_free_mode = true # The docks give the room to the UI screen.
	var bottom := find_one("Button", func(n): return n.text == "Debugger") as Button
	if bottom and bottom.button_pressed:
		bottom.button_pressed = false # And the debugger panel, closed.
	await wait(2.5)
	var ui := find_one("HtmlUIEditor")
	check("the UI main screen is there", ui != null)
	if ui == null:
		return
	scope = ui
	check("the note can be selected in the UI tab", select_dom("#note"))
	check("its rule is in the UI tab's Styles pane", await wait_for(func(): return not row_of(".note", "color").is_empty(), 10.0))
	await toggle(".note", "color", false)
	await toggle(".note", "margin", false)
	await wait(1.0)
	var emptied := block_of(".note")
	var off := 0
	for r in emptied.get("rows", []):
		off += 0 if r["check"].button_pressed else 1
	check("the emptied rule stays listed in the UI tab", not emptied.is_empty() and off == 2, str(off))
	check("the UI tab's file has them commented out", file_text("res://theme.css").contains("/* color: limegreen; */"))
	var file_toggle := find_one("Button", func(n): return n.text == "File") as Button
	if file_toggle and file_toggle.button_pressed:
		file_toggle.button_pressed = false # The file view takes room this look wants for the rules.
	await wait(0.8)
	await shot("ui_emptied_rule")
	await toggle(".note", "color", true)
	await toggle(".note", "margin", true)
	await wait(1.0)
	check("switched back on, the file is as it was", file_text("res://theme.css") == original_css)
	select_dom("#hint")
	check("the hint lists the panel's style attribute in the UI tab", await wait_for(func(): return not row_of("element.style", "color", true).is_empty(), 10.0))
	await edit_value("element.style", "color", "hotpink", true)
	check("the UI tab edits the panel's style attribute", file_text("res://ui.html").contains("color: hotpink; margin: 40px;"))
	await wait(1.0)
	pane_tab("Computed")
	await wait(1.0)
	var cpane := find_one("HtmlUIComputedPane") as Control
	check("the UI tab has the Computed pane", cpane != null)
	if cpane:
		var filter := cpane.get_child(0).get_child(0) as LineEdit
		filter.text = "color"
		filter.text_changed.emit("color")
		await wait(0.6)
		var trees: Array = []
		find_all(cpane, "Tree", trees)
		var tree: Tree = trees[0]
		var it := tree.get_root().get_first_child()
		var opened := false
		while it:
			if it.get_text(0) == "color":
				it.collapsed = false
				opened = true
				await wait(0.5)
				var inherited_child := it.get_first_child()
				check("a property opens to where it comes from", inherited_child != null and inherited_child.get_text(0).contains("inherited from"), inherited_child.get_text(0) if inherited_child else "")
			it = it.get_next()
		check("the UI tab's Computed pane lists color", opened)
		await wait(0.8)
		await shot("ui_computed")
	pane_tab("Styles")
	await wait(0.5)

func _finish() -> void:
	log_("SUMMARY %d passed, %d failed" % [passes, failures])
	EditorInterface.stop_playing_scene()
	await get_tree().create_timer(1.0).timeout
	get_tree().quit(1 if failures > 0 else 0)
