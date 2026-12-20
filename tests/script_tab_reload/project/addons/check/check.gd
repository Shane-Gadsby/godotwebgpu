@tool
extends EditorPlugin


func _enter_tree() -> void:
	_run.call_deferred()


func _run() -> void:
	while EditorInterface.get_resource_filesystem().is_scanning():
		await get_tree().process_frame
	# Reload changed files without asking first (the run uses its own editor settings).
	EditorInterface.get_editor_settings().set_setting("text_editor/behavior/files/auto_reload_scripts_on_external_change", true)
	EditorInterface.open_scene_from_path("res://main.tscn")
	var paths: Array[String] = ["res://first.gd", "res://second.gd"]
	await get_tree().create_timer(2.0).timeout
	print("[TAB-RELOAD] open scripts: ", EditorInterface.get_script_editor().get_open_scripts().size())
	for path in paths:
		var file := FileAccess.open(path, FileAccess.WRITE)
		file.store_string("extends Node\n\nvar changed_outside: int = 1\n\n\nfunc _ready() -> void:\n    pass\n\n\n")
		file.close()
	EditorInterface.get_script_editor().reload_open_files()
	# Running the game saves first, and a save tidies the text of every open script: tabs for indentation, one newline at the end.
	EditorInterface.save_scene()
	for path in paths:
		if not FileAccess.get_file_as_string(path).ends_with("\n\tpass\n"):
			print("[TAB-RELOAD] not tidied: ", path)
	# Longer than the delay before the editor checks a changed script.
	await get_tree().create_timer(4.0).timeout
	for script in EditorInterface.get_script_editor().get_open_scripts():
		if not script.source_code.contains("changed_outside"):
			print("[TAB-RELOAD] not reloaded: ", script.resource_path)
	print("[TAB-RELOAD] done")
	get_tree().quit()
