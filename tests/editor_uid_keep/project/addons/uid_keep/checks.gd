@tool
extends EditorPlugin

# Run by tests/editor_uid_keep/run.sh in a headless editor, on a copy of this project that has been opened once.
# PHASE=open checks files that come back while the editor runs; PHASE=closed the ones replaced between two sessions;
# PHASE=changed, in a windowed editor, a UID that really changes.

var fs: EditorFileSystem
var failures := 0

func _enter_tree() -> void:
	fs = EditorInterface.get_resource_filesystem()
	_run.call_deferred()

func _check(p_name: String, p_ok: bool, p_detail := "") -> void:
	print("[UID-KEEP] %s %s%s" % [p_name, "PASS" if p_ok else "FAIL", "" if p_ok else " (" + p_detail + ")"])
	if not p_ok:
		failures += 1

func _settle() -> void:
	for i in 5:
		await get_tree().process_frame
	while fs.is_scanning() or fs.is_importing():
		await get_tree().process_frame
	for i in 5:
		await get_tree().process_frame

func _scan() -> void:
	fs.scan_sources()
	await _settle()

func _write(p_path: String, p_text: String) -> void:
	var f := FileAccess.open(p_path, FileAccess.WRITE)
	f.store_string(p_text)
	f.close()

func _svg(p_color: String) -> String:
	return '<svg xmlns="http://www.w3.org/2000/svg" width="8" height="8"><rect width="8" height="8" fill="%s"/></svg>' % p_color

func _delete(p_path: String) -> void:
	DirAccess.remove_absolute(ProjectSettings.globalize_path(p_path))

func _import_uid(p_path: String) -> String:
	var c := ConfigFile.new()
	return c.get_value("remap", "uid", "") if c.load(p_path + ".import") == OK else "no .import"

func _import_scale(p_path: String) -> float:
	var c := ConfigFile.new()
	return c.get_value("params", "svg/scale", 0.0) if c.load(p_path + ".import") == OK else -1.0

func _sidecar(p_path: String) -> String:
	return FileAccess.get_file_as_string(p_path + ".uid").strip_edges()

func _run() -> void:
	await _settle()
	match OS.get_environment("PHASE"):
		"closed":
			await _closed()
		"changed":
			await _changed()
		_:
			await _open()
	print("[UID-KEEP] %d failures" % failures)
	get_tree().quit(1 if failures else 0)

func _open() -> void:
	# The file goes, the editor notices, then another one arrives in its place: what broke the jam game.
	_write("res://a.svg", _svg("red"))
	await _scan()
	var uid := _import_uid("res://a.svg")
	var c := ConfigFile.new()
	c.load("res://a.svg.import")
	c.set_value("params", "svg/scale", 2.0)
	c.save("res://a.svg.import")
	await _scan()
	_delete("res://a.svg")
	await _scan()
	_check("a deleted file's .import goes with it", not FileAccess.file_exists("res://a.svg.import"))
	_write("res://a.svg", _svg("blue"))
	await _scan()
	_check("a file that comes back keeps its UID", _import_uid("res://a.svg") == uid, "%s, was %s" % [_import_uid("res://a.svg"), uid])
	_check("and its import settings", _import_scale("res://a.svg") == 2.0, str(_import_scale("res://a.svg")))
	_check("and the UID loads the new contents", ResourceLoader.exists(uid) and load(uid) is Texture2D)

	# The same through update_file(), as the FileSystem dock deletes.
	_delete("res://a.svg")
	fs.update_file("res://a.svg")
	await _settle()
	_write("res://a.svg", _svg("green"))
	fs.update_file("res://a.svg")
	fs.reimport_files(["res://a.svg"])
	await _settle()
	_check("a file deleted in the editor that comes back keeps its UID", _import_uid("res://a.svg") == uid, _import_uid("res://a.svg"))

	# Only the .import goes, and the contents change.
	_delete("res://a.svg.import")
	_write("res://a.svg", _svg("pink"))
	await _scan()
	_check("a lost .import is written again with the same UID", _import_uid("res://a.svg") == uid, _import_uid("res://a.svg"))

	# A script, whose UID is in a .uid file.
	_write("res://s.gd", "extends Node\n")
	await _scan()
	var script_uid := _sidecar("res://s.gd")
	_delete("res://s.gd")
	await _scan()
	_write("res://s.gd", "extends Node2D\n")
	await _scan()
	_check("a script that comes back keeps its UID", _sidecar("res://s.gd") == script_uid and script_uid.begins_with("uid://"), _sidecar("res://s.gd"))

	# Moved outside the editor with its .import: the UID went with it, so a new file at the old path needs its own.
	_write("res://m.svg", _svg("red"))
	await _scan()
	var moved := _import_uid("res://m.svg")
	DirAccess.rename_absolute(ProjectSettings.globalize_path("res://m.svg"), ProjectSettings.globalize_path("res://n.svg"))
	DirAccess.rename_absolute(ProjectSettings.globalize_path("res://m.svg.import"), ProjectSettings.globalize_path("res://n.svg.import"))
	await _scan()
	_write("res://m.svg", _svg("blue"))
	await _scan()
	_check("a moved file takes its UID along", _import_uid("res://n.svg") == moved, _import_uid("res://n.svg"))
	_check("and the old path gets a new one", _import_uid("res://m.svg") != moved and _import_uid("res://m.svg").begins_with("uid://"), _import_uid("res://m.svg"))

	_write("res://closed.svg", _svg("red"))
	_write("res://closed.gd", "extends Node\n")
	_write("res://lost.svg", _svg("red"))
	await _scan()
	_write("res://expected.txt", "%s\n%s\n%s\n" % [_import_uid("res://closed.svg"), _sidecar("res://closed.gd"), _import_uid("res://lost.svg")])

func _closed() -> void:
	var expected := FileAccess.get_file_as_string("res://expected.txt").split("\n")
	_check("closed: a replaced file without its .import keeps its UID", _import_uid("res://closed.svg") == expected[0], _import_uid("res://closed.svg"))
	_check("closed: a replaced script without its .uid keeps its UID", _sidecar("res://closed.gd") == expected[1], _sidecar("res://closed.gd"))
	_write("res://lost.svg", _svg("blue"))
	await _scan()
	_check("closed: a file deleted in one session and back in the next keeps its UID", _import_uid("res://lost.svg") == expected[2], _import_uid("res://lost.svg"))

func _changed() -> void:
	# A UID that really changes, with a script and a scene that name the old one.
	_write("res://c.svg", _svg("red"))
	await _scan()
	var old := _import_uid("res://c.svg")
	_write("res://user.gd", "extends Node\n\nconst A = preload(\"%s\")\nconst B = \"%sx\"\n" % [old, old])
	_write("res://user.tscn", "[gd_scene format=3]\n\n[ext_resource type=\"Texture2D\" uid=\"%s\" path=\"res://c.svg\" id=\"1\"]\n\n[node name=\"S\" type=\"Sprite2D\"]\ntexture = ExtResource(\"1\")\n" % old)
	await _scan()
	var text := FileAccess.get_file_as_string("res://c.svg.import")
	await get_tree().create_timer(1.1).timeout # Modification times are whole seconds.
	_write("res://c.svg.import", text.replace(old, "uid://b5qxfqwerty12"))
	await _scan()
	_check("a .import with another UID is accepted", _import_uid("res://c.svg") == "uid://b5qxfqwerty12", _import_uid("res://c.svg"))
	var dialog := EditorInterface.get_base_control().find_child("UIDChangeDialog", true, false) as ConfirmationDialog
	_check("the editor asks about the files that use the old one", dialog != null and dialog.visible)
	if dialog:
		var shots := OS.get_environment("SHOTS")
		if not shots.is_empty():
			for i in 20:
				await get_tree().process_frame
			dialog.get_texture().get_image().save_png(shots.path_join("uid_changed_dialog.png"))
		dialog.get_ok_button().pressed.emit()
		await _settle()
	var script_text := FileAccess.get_file_as_string("res://user.gd")
	_check("the script that named the old UID is updated", script_text.contains("\"uid://b5qxfqwerty12\"") and not script_text.contains("\"%s\"" % old), script_text)
	_check("a longer UID that starts the same is left alone", script_text.contains("\"%sx\"" % old))
	_check("the scene too", FileAccess.get_file_as_string("res://user.tscn").contains("uid://b5qxfqwerty12"))
