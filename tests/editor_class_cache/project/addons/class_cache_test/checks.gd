@tool
extends EditorPlugin

# Run by tests/editor_class_cache/run.sh in a headless editor, on a copy of this project that has been opened once.

var fs: EditorFileSystem
var failures := 0

func _enter_tree() -> void:
	fs = EditorInterface.get_resource_filesystem()
	# Plugins start after the first scan has loaded the global class names, before the full scan.
	_check("startup: a .gd class name is known", _has("Twin"))
	_check("startup: a .gdb class name is known", _has("Food"))
	_run.call_deferred()

func _has(p_class: String) -> bool:
	for c in ProjectSettings.get_global_class_list():
		if String(c["class"]) == p_class:
			return true
	return false

func _check(p_name: String, p_ok: bool) -> void:
	print("[CLASS-CACHE] %s %s" % [p_name, "PASS" if p_ok else "FAIL"])
	if not p_ok:
		failures += 1

func _frames(p_count: int) -> void:
	for i in p_count:
		await get_tree().process_frame

func _scan() -> void:
	fs.scan_sources()
	await _frames(3)
	while fs.is_scanning():
		await get_tree().process_frame
	await _frames(5)

func _start_of_second() -> void:
	# Leaves most of a second for steps that must share one modification time.
	while true:
		var t := Time.get_unix_time_from_system()
		if t - floor(t) < 0.1:
			return
		await get_tree().process_frame

func _write(p_path: String, p_text: String) -> void:
	var f := FileAccess.open(p_path, FileAccess.WRITE)
	f.store_string(p_text)
	f.close()

func _run() -> void:
	while fs.is_scanning():
		await get_tree().process_frame
	await _frames(5)
	var food := ProjectSettings.globalize_path("res://scripts/food.gdb")
	var food_text := FileAccess.get_file_as_string(food)
	load("res://scripts/user.gdb") # Loads food.gdb too, as an open scene would.

	# A save in two steps (truncate, then write) caught in the middle by a scan, finished in the same second.
	await _start_of_second()
	_write(food, "")
	await _scan()
	_write(food, food_text + "\n// Saved again.\n")
	await _scan()
	await get_tree().create_timer(1.2).timeout
	await _scan()
	_check("a save caught half done comes back at the next scan", _has("Food"))

	# A safe write (new text to a temporary file, the old one renamed away, the new one renamed in), with a scan in the gap.
	await _start_of_second()
	_write(food + ".tmp", food_text + "\n// Saved safely.\n")
	DirAccess.rename_absolute(food, food + ".old")
	await _scan()
	DirAccess.rename_absolute(food + ".tmp", food)
	DirAccess.remove_absolute(food + ".old")
	await get_tree().create_timer(1.2).timeout
	await _scan()
	_check("a file renamed in after a scan saw it missing comes back", _has("Food"))

	# A script nothing has loaded, its class renamed outside the editor.
	await get_tree().create_timer(1.2).timeout
	_write(ProjectSettings.globalize_path("res://scripts/zed.gd"), "class_name Zed2\nextends Resource\n")
	await _scan()
	_check("a class renamed outside the editor in a script that is not loaded", _has("Zed2") and not _has("Zed"))

	var cache := FileAccess.get_file_as_string("res://.godot/global_script_class_cache.cfg")
	_check("the saved class list has the classes", _has("Food") and cache.contains("Food") and cache.contains("Twin") and cache.contains("Zed2"))
	print("[CLASS-CACHE] DONE %d" % failures)
	get_tree().quit(1 if failures else 0)
