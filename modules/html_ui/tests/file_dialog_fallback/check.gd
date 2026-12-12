# <input type=file> where the display server has no native file dialog (a headless one): the engine's FileDialog opens in the view's window,
# set to open one file, on the file system, with the field's `accept` as its filter, and its answer is the field's file. Cancelling leaves it.
# Exit code 0 when all of that holds. (A unit test cannot build a FileDialog: the doctest environment has no theme for it.)
extends SceneTree

var failures := 0

func check(name: String, ok: bool, detail := "") -> void:
	print("%s %s %s" % ["PASS" if ok else "FAIL", name, detail])
	if not ok:
		failures += 1

func _initialize() -> void:
	_run()

func _dialogs() -> Array:
	return root.get_children().filter(func(n): return n is FileDialog)

func _run() -> void:
	var view: Control = ClassDB.instantiate("HtmlView")
	view.set("content_minimum_size", false)
	root.add_child(view)
	view.size = Vector2(640, 480)
	view.call("load_html_string", "<style>body{margin:12px;font:14px Arial}</style><input id=f type=file accept='.png,.jpg'><input id=m type=file multiple style='margin-left:200px'>")
	view.call("update_now")
	for i in 5:
		await process_frame
	check("the display server has no native file dialog", not DisplayServer.has_feature(DisplayServer.FEATURE_NATIVE_DIALOG_FILE))
	var f = view.call("query_selector", "#f")
	var changes := []
	f.add_event_listener("change", func(_e): changes.append(1))
	var r: Rect2 = f.get_bounding_rect()
	var c := r.position + Vector2(30, r.size.y / 2.0)
	await _click(c)
	var dialogs := _dialogs()
	check("a click on the button opens a FileDialog", dialogs.size() == 1)
	if dialogs.size() == 1:
		var d: FileDialog = dialogs[0]
		check("it opens one file", d.file_mode == FileDialog.FILE_MODE_OPEN_FILE)
		check("on the file system", d.access == FileDialog.ACCESS_FILESYSTEM)
		check("with the field's accept as its filter", d.filters.size() == 1 and d.filters[0].begins_with("*.png,*.jpg"), str(d.filters))
		d.emit_signal("file_selected", "/tmp/picked.png")
		await process_frame
		check("its answer is the field's file", f.get_files() == PackedStringArray(["/tmp/picked.png"]), str(f.get_files()))
		check("change fired once", changes.size() == 1)
	for i in 5:
		await process_frame
	await _click(c)
	dialogs = _dialogs().filter(func(n): return not n.is_queued_for_deletion())
	check("a second click opens another", dialogs.size() >= 1)
	if dialogs.size() >= 1:
		dialogs[dialogs.size() - 1].emit_signal("canceled")
		await process_frame
		check("cancelling leaves the file as it was", f.get_files() == PackedStringArray(["/tmp/picked.png"]))
	var m = view.call("query_selector", "#m")
	var mr: Rect2 = m.get_bounding_rect()
	await _click(mr.position + Vector2(30, mr.size.y / 2.0))
	var multi := _dialogs().filter(func(n): return not n.is_queued_for_deletion() and n.file_mode == FileDialog.FILE_MODE_OPEN_FILES)
	check("a multiple field opens one that takes several files", multi.size() >= 1)
	# A quick click (board task 305): move, press and release all parsed before one process step, as a browser delivers a click that
	# was fast. The press opens the dialog and the release changes nothing about that. A click on empty page is the control.
	for dlg in _dialogs():
		dlg.queue_free()
	for i in 3:
		await process_frame
	await _quick_click(Vector2(600, 440))
	check("a quick click on empty page opens nothing", _dialogs().filter(func(n): return not n.is_queued_for_deletion()).size() == 0)
	await _quick_click(c)
	var quick := _dialogs().filter(func(n): return not n.is_queued_for_deletion())
	check("a quick click (press and release in one frame) opens the dialog", quick.size() == 1)
	quit(1 if failures > 0 else 0)

func _click(p: Vector2) -> void:
	var mv := InputEventMouseMotion.new()
	mv.position = p
	mv.global_position = p
	Input.parse_input_event(mv)
	await process_frame
	var d := InputEventMouseButton.new()
	d.position = p
	d.global_position = p
	d.button_index = MOUSE_BUTTON_LEFT
	d.pressed = true
	d.button_mask = MOUSE_BUTTON_MASK_LEFT
	Input.parse_input_event(d)
	await process_frame
	var u := d.duplicate()
	u.pressed = false
	u.button_mask = 0
	Input.parse_input_event(u)
	for i in 6:
		await process_frame

func _quick_click(p: Vector2) -> void:
	var mv := InputEventMouseMotion.new()
	mv.position = p
	mv.global_position = p
	Input.parse_input_event(mv)
	var d := InputEventMouseButton.new()
	d.position = p
	d.global_position = p
	d.button_index = MOUSE_BUTTON_LEFT
	d.pressed = true
	d.button_mask = MOUSE_BUTTON_MASK_LEFT
	Input.parse_input_event(d)
	var u := d.duplicate()
	u.pressed = false
	u.button_mask = 0
	Input.parse_input_event(u)
	for i in 4:
		await process_frame
