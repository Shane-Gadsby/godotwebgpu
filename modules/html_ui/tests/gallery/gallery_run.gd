extends SceneTree
## The gallery tier (task 656): every page of a folder in every state, look, colour scheme and text scale of the standard set, as the editor's
## gallery dock shows them (HtmlUIGallery), each held against its golden picture.
##
##   gallery_run.gd -- [--root=res://ui_kit] [--golden=res://tests/gallery/golden] [--kit=res://ui_kit/kit.gd]
##       [--pictures] [--update-goldens] [--only=screens/menu,hud] [--matrix=standard|all|rest] [--tolerance=0.004] [--scale=0.5]
##
## Without --pictures (headless, seconds) every cell is built on a view that is not drawn: the page loads, its look, scheme and text scale
## apply, the state holds on an element, and the engine logs no error or warning. With --pictures (a window: tests/gallery/run.sh puts it
## on a hidden display) every cell is drawn and compared with <golden>/<cell id>.png; a golden with no cell is stale and fails too.
## --update-goldens writes the pictures instead (look at them, then commit). The exit code is the number of failures.


## Collects every error and warning the engine logs.
class ErrorCatcher extends Logger:
	var messages: PackedStringArray = []

	func _log_error(function: String, file: String, line: int, code: String, rationale: String, _editor_notify: bool, error_type: int, _backtraces: Array[ScriptBacktrace]) -> void:
		messages.append("%s %s:%d %s" % ["WARNING" if error_type == ERROR_TYPE_WARNING else "ERROR", file.get_file(), line, rationale if not rationale.is_empty() else code])


var catcher := ErrorCatcher.new()
var failures := 0
var checked := 0


func _initialize() -> void:
	OS.add_logger(catcher)
	_run.call_deferred()


func _option(args: PackedStringArray, key: String, fallback: String) -> String:
	for a in args:
		if a.begins_with("--%s=" % key):
			return a.get_slice("=", 1)
	return fallback


func _fail(what: String, detail: String = "") -> void:
	failures += 1
	print("FAIL  %s" % what)
	if not detail.is_empty():
		print("        " + detail.replace("\n", "\n        "))


func _run() -> void:
	var args := OS.get_cmdline_user_args()
	var folder := _option(args, "root", "res://ui_kit")
	var golden := _option(args, "golden", "res://tests/gallery/golden")
	var kit_script := _option(args, "kit", "res://ui_kit/kit.gd")
	var matrix := _option(args, "matrix", "standard")
	var tolerance := float(_option(args, "tolerance", "0.004"))
	var only := _option(args, "only", "")
	var pictures := args.has("--pictures") or args.has("--update-goldens")
	var update := args.has("--update-goldens")
	root.size = Vector2i(480, 270)
	root.content_scale_mode = Window.CONTENT_SCALE_MODE_DISABLED
	# A kit starts the way the game starts it (its components, translations, saved settings), from a clean user folder.
	if ResourceLoader.exists(kit_script):
		for f in ["user://ui_kit_settings.cfg", "user://ui_kit_input.cfg"]:
			if FileAccess.file_exists(f):
				DirAccess.remove_absolute(ProjectSettings.globalize_path(f))
		load(kit_script).get_instance()
	var gallery := HtmlUIGallery.new()
	root.add_child(gallery)
	gallery.output_dir = _option(args, "output", "user://gallery_output")
	gallery.image_scale = float(_option(args, "scale", "0.5"))
	var count := gallery.scan(folder)
	print("%d pages in %s" % [count, folder])
	if count == 0:
		_fail("scan", "no page in %s" % folder)
	for problem in gallery.get_problems():
		_fail("scan", problem)
	var entries: PackedStringArray = []
	if not only.is_empty():
		for e in gallery.get_entries():
			if Array(only.split(",")).any(func(o): return String(e["id"]).contains(o)):
				entries.append(e["id"])
	var cells: Array
	match matrix:
		"all":
			cells = gallery.make_cells({"entries": entries, "styles": ["*"], "variants": ["*"], "schemes": ["", "dark"], "scales": [1.0, 1.5]})
		"rest":
			cells = gallery.make_cells({"entries": entries, "states": ["rest"]})
		_:
			cells = gallery.make_standard_cells(entries)
	print("%d cells (%s)" % [cells.size(), matrix])
	catcher.messages.clear()
	if pictures:
		await _pictures(gallery, cells, golden, tolerance, update, only.is_empty() and matrix == "standard")
	else:
		_inspect(gallery, cells)
	print("%d cells checked, %d failed" % [checked, failures])
	gallery.restore_input_device()
	quit(mini(failures, 255))


## Headless: the cells are built, not drawn.
func _inspect(gallery: HtmlUIGallery, cells: Array) -> void:
	for cell in cells:
		catcher.messages.clear()
		var r: Dictionary = gallery.inspect_cell(cell)
		checked += 1
		var problems: PackedStringArray = []
		if r.is_empty():
			problems.append("the page did not load")
		else:
			if cell["state"] != "rest" and not r["found"]:
				problems.append("nothing to put the state %s on" % cell["state"])
			var forced: Dictionary = r["forced"]
			match cell["state"]:
				"hover":
					if not forced["hover"]:
						problems.append("not held hover")
				"pressed":
					if not (forced["hover"] and forced["active"]):
						problems.append("not held pressed")
				"focus", "pad_focus":
					if not forced["focus"]:
						problems.append("not held focus")
				"disabled":
					if not r["disabled_present"]:
						problems.append("no disabled element")
			if cell["state"] == "pad_focus" and r["device"] != "gamepad":
				problems.append("the input device is %s, not a gamepad" % r["device"])
			if cell["state"] != "pad_focus" and r["device"] != "keyboard":
				problems.append("the input device is %s, not the keyboard" % r["device"])
			if not is_equal_approx(r["text_scale"], cell["scale"]):
				problems.append("text scale %s, wanted %s" % [r["text_scale"], cell["scale"]])
		for m in catcher.messages:
			problems.append("engine said: " + m)
		if problems.is_empty():
			print("PASS  %s" % cell["id"])
		else:
			_fail(cell["id"], "\n".join(problems))


## In a window: every cell drawn, then compared (or written).
func _pictures(gallery: HtmlUIGallery, cells: Array, golden: String, tolerance: float, update: bool, whole: bool) -> void:
	if DisplayServer.get_name() == "headless":
		_fail("pictures", "this run has no renderer: run it under xvfb-run with --rendering-driver vulkan (tests/gallery/run.sh --pictures)")
		return
	var rest_hash := {}
	var same_as_rest: PackedStringArray = []
	gallery.cell_rendered.connect(func(cell: Dictionary, image: Image) -> void:
		checked += 1
		# A state that draws the same as rest is a state the page does not style (a disabled primary button keeps its accent colour):
		# said at the end, not a failure.
		var plain: bool = cell["style"] == "" and cell["variant"] == "" and cell["scheme"] == "" and is_equal_approx(cell["scale"], 1.0)
		if plain and cell["state"] == "rest":
			rest_hash[cell["entry"]] = hash(image.get_data())
		elif plain and rest_hash.get(cell["entry"], 0) == hash(image.get_data()):
			same_as_rest.append(cell["id"])
		var problems := ""
		if not gallery.compare_cell(cell, image, golden, tolerance, update):
			problems = gallery.get_last_failure()
		for m in catcher.messages:
			problems += "\nengine said: " + m
		catcher.messages.clear()
		if problems.is_empty():
			print("%s  %s" % ["WROTE" if update else "PASS ", cell["id"]])
		else:
			_fail(cell["id"], problems.strip_edges()))
	gallery.cell_failed.connect(func(cell: Dictionary, message: String) -> void:
		checked += 1
		_fail(cell["id"], message))
	gallery.queue_cells(cells)
	await gallery.queue_finished
	for id in same_as_rest:
		print("NOTE  %s draws the same as rest" % id)
	if whole and not update:
		# A golden that no cell asks for is a picture of something that is gone: it would pass for ever, so it fails.
		var ids := {}
		for cell in cells:
			ids[cell["id"]] = true
		for stale in _golden_files(golden):
			var id: String = stale.trim_prefix(golden.rstrip("/") + "/").trim_suffix(".png")
			if not ids.has(id):
				_fail("stale golden", "%s has no cell" % stale)


func _golden_files(dir: String) -> PackedStringArray:
	var out: PackedStringArray = []
	var da := DirAccess.open(dir)
	if da == null:
		return out
	for sub in da.get_directories():
		out.append_array(_golden_files(dir.path_join(sub)))
	for f in da.get_files():
		if f.ends_with(".png"):
			out.append(dir.path_join(f))
	return out
