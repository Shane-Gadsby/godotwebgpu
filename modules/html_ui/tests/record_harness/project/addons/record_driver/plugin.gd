@tool
extends EditorPlugin

# Drives the HTML UI tab's Record button in a real editor with a running game (tests/record_harness/README.md). RECORD_TEST=1 runs the
# checks and quits with the number that failed. Real input: the clicks and keys are X events sent with xdotool to the game's window, so
# they take the whole way (window, Input, HtmlView) that a player's do. Lines: "[RECORD-TEST] PASS|FAIL <name> <detail>".

var base: Control
var scope: Node
var failures := 0
var passes := 0
var game_window := ""

func _enter_tree() -> void:
	base = EditorInterface.get_base_control()
	if OS.get_environment("RECORD_TEST") == "1":
		_run.call_deferred()

# ---- Helpers ----

func log_(m: String) -> void:
	print("[RECORD-TEST] ", m)

func check(name: String, ok: bool, detail := "") -> void:
	if ok:
		passes += 1
	else:
		failures += 1
	log_("%s %s %s" % ["PASS" if ok else "FAIL", name, detail])

func wait(s: float) -> void:
	await get_tree().create_timer(s).timeout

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

func game_state() -> Dictionary:
	var p := "user://state.json"
	if not FileAccess.file_exists(p):
		return {}
	var v = JSON.parse_string(FileAccess.get_file_as_string(p))
	return v if v is Dictionary else {}

func xdo(args: Array) -> String:
	var out: Array = []
	OS.execute("xdotool", args, out, true)
	return "".join(out).strip_edges()

# ---- Input to the game ----

func find_game_window() -> bool:
	for id in xdo(["search", "--name", "(DEBUG)"]).split("\n"):
		if id != "":
			game_window = id
			return true
	return false

func window_origin() -> Vector2:
	var shell := xdo(["getwindowgeometry", "--shell", game_window])
	var o := Vector2.ZERO
	for line in shell.split("\n"):
		if line.begins_with("X="):
			o.x = float(line.substr(2))
		elif line.begins_with("Y="):
			o.y = float(line.substr(2))
	return o

# A left click on the middle of the element whose rectangle (x, y, w, h in window pixels) the game reported.
func click_rect(rect: Array) -> void:
	var o := window_origin()
	var p := o + Vector2(rect[0] + rect[2] / 2.0, rect[1] + rect[3] / 2.0)
	xdo(["mousemove", str(int(p.x)), str(int(p.y))])
	await wait(0.3)
	xdo(["mousemove_relative", "1", "1"])
	await wait(0.2)
	xdo(["click", "1"])
	await wait(0.5)

func type_text(text: String) -> void:
	xdo(["windowfocus", "--sync", game_window])
	await wait(0.2)
	xdo(["type", "--delay", "80", text])
	await wait(0.6)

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
				var p: Node = t
				while p:
					if p is SplitContainer and p.vertical:
						p.split_offset = -420
						break
					p = p.get_parent()
				return true
	return false

func status_text() -> String:
	var last := ""
	var labels: Array = []
	find_all(scope, "Label", labels)
	for l in labels:
		if l.is_visible_in_tree() and l.text.begins_with("Recorded"):
			last = l.text
	return last

func recordings() -> PackedStringArray:
	var out := PackedStringArray()
	var dir := DirAccess.open("res://tests/recordings")
	if dir:
		for f in dir.get_files():
			if f.ends_with(".gd"):
				out.append("res://tests/recordings/" + f)
	return out

# ---- The run ----

func _run() -> void:
	DirAccess.remove_absolute(ProjectSettings.globalize_path("user://state.json"))
	await get_tree().create_timer(5.0).timeout
	EditorInterface.play_main_scene()
	if not await wait_for(func(): return game_state().has("open") and not game_state()["open"].is_empty(), 40.0):
		check("the game runs", false, "no state from the game")
		_finish()
		return
	log_("GAME_UP")
	await wait(2.0)
	check("the game window is found", find_game_window(), game_window)
	check("the debugger tab opens", await open_debugger())
	await wait(2.0)

	var record := find_one("Button", func(n): return n.text == "Record") as Button
	check("the HTML UI tab has a Record button", record != null)
	if record == null:
		_finish()
		return
	check("it is a toggle, not pressed", record.toggle_mode and not record.button_pressed)

	# 1. Record: press the button, then act in the game with real input.
	record.button_pressed = true
	await wait(1.5)
	check("recording: the button stays pressed once the game answers", record.button_pressed)
	await shot("recording_started")
	await click_rect(game_state()["open"])
	check("the game opened the dialog", await wait_for(func(): return game_state().get("dialog_shown", false), 5.0))
	await wait(0.5)
	await click_rect(game_state()["nm"])
	await type_text("Ada")
	check("the game typed the name", await wait_for(func(): return game_state().get("nm_value", "") == "Ada", 5.0), str(game_state().get("nm_value")))
	await shot("recording_typed")
	await click_rect(game_state()["ok"])
	check("the game greeted Ada", await wait_for(func(): return game_state().get("out", "") == "Hello Ada", 5.0), str(game_state().get("out")))
	await wait(0.5)
	check("still recording", record.button_pressed)
	await shot("recording_before_stop")

	# 2. Stop: the script is written to res://tests/recordings/ and opened.
	record.button_pressed = false
	var wrote := await wait_for(func(): return recordings().size() > 0, 10.0)
	check("stopping writes a script to res://tests/recordings/", wrote, ", ".join(recordings()))
	if not wrote:
		_finish()
		return
	var path := recordings()[0]
	var text := FileAccess.get_file_as_string(path)
	for line in text.split("\n"):
		log_("SCRIPT | " + line)
	check("it is named after the page, not the view's auto name", path.get_file().begins_with("ui_"), path.get_file())
	check("the button is released", not record.button_pressed)
	check("the tab says where it wrote it", await wait_for(func(): return status_text().contains(path), 5.0), status_text())
	check("the script is a replayable test", text.contains("static func run(t: HtmlUITester) -> bool"))
	check("it clicks Open by id", text.contains("#open"))
	check("it types the name by id", text.contains("\"Ada\"") and text.contains("#nm"))
	check("it clicks OK by data-test", text.contains("data-test"))
	check("it picks nothing by its place in the page", not text.contains("fragile"))
	await wait(1.0)
	var editing := EditorInterface.get_script_editor().get_current_script()
	check("the script is open in the script editor", editing != null and editing.resource_path == path, str(editing.resource_path if editing else ""))
	await shot("recording_written")
	EditorInterface.set_main_screen_editor("Script")
	await wait(1.5)
	await shot("recording_script")
	EditorInterface.set_main_screen_editor("Game")
	await wait(0.5)

	# 3. Replay it with HtmlUITester: green on the page the game ran, red on a page that has changed.
	var script: GDScript = ResourceLoader.load(path, "", ResourceLoader.CACHE_MODE_IGNORE)
	check("the script compiles", script != null and script.get_class() == "GDScript")
	if script != null:
		var html := FileAccess.get_file_as_string("res://ui.html")
		var t := HtmlUITester.from_html(html, Vector2(640, 360))
		RecordPage.wire(t.get_view())
		var ok = script.call("run", t)
		check("it replays green", ok == true and t.get_failures().is_empty(), str(t.get_failures()))
		check("and the replay did what the player did", str(t.get_view().get_element_by_id("out").text_content) == "Hello Ada")
		var t2 := HtmlUITester.from_html(html.replace("id=\"nm\"", "id=\"name2\""), Vector2(640, 360))
		RecordPage.wire(t2.get_view())
		var ok2 = script.call("run", t2)
		check("on a page whose field was renamed it fails", ok2 == false and not t2.get_failures().is_empty(), str(t2.get_failures()))
		var t3 := HtmlUITester.from_html(html.replace("data-test=\"ok\"", "data-test=\"done\""), Vector2(640, 360))
		RecordPage.wire(t3.get_view())
		var ok3 = script.call("run", t3)
		check("and on one whose OK button lost its data-test", ok3 == false and not t3.get_failures().is_empty(), str(t3.get_failures()))
	_finish()

# What the debugger's Errors tab lists: a recording must not make the game print errors.
func game_errors() -> PackedStringArray:
	var out := PackedStringArray()
	var tabs: Array = []
	find_all(base, "TabContainer", tabs)
	for t in tabs:
		for i in t.get_tab_count():
			if t.get_tab_title(i).begins_with("Errors"):
				var trees: Array = []
				find_all(t.get_tab_control(i), "Tree", trees)
				for tree in trees:
					var it: TreeItem = tree.get_root().get_first_child() if tree.get_root() else null
					while it:
						out.append(it.get_text(1) if tree.columns > 1 else it.get_text(0))
						it = it.get_next()
	return out

func _finish() -> void:
	var errors := PackedStringArray()
	for e in game_errors():
		# What a hidden display with no sound server always says; not the recording's.
		if e.contains("_create_xic") or e.contains("init_output_device") or e.contains("audio drivers failed"):
			continue
		errors.append(e)
		log_("game error: " + e)
	check("the game printed no errors", errors.is_empty(), str(errors.size()))
	log_("SUMMARY %d passed, %d failed" % [passes, failures])
	EditorInterface.stop_playing_scene()
	await get_tree().create_timer(1.0).timeout
	get_tree().quit(1 if failures > 0 else 0)
