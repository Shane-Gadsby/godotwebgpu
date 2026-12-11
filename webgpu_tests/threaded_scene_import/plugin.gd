@tool
extends EditorPlugin

# The MRP of upstream godotengine/godot#125614: a thread load()s an unimported glTF while the editor's first scan runs.
var _thread: Thread


func _enter_tree() -> void:
	print("[repro] plugin entered, first scan running: ", EditorInterface.get_resource_filesystem().is_scanning())
	_thread = Thread.new()
	_thread.start(_load_on_thread)


func _load_on_thread() -> void:
	print("[repro] thread loading res://models/zz_target.glb")
	var scene: Resource = load("res://models/zz_target.glb")
	print("[repro] thread done, loaded: ", scene)
	_finish.call_deferred(scene != null)


func _finish(p_loaded: bool) -> void:
	_thread.wait_to_finish()
	# Let the first scan end before quitting, so the exit code says something about the import and not the abort.
	var fs := EditorInterface.get_resource_filesystem()
	while fs.is_scanning():
		await get_tree().process_frame
	print("[repro] RESULT ", "loaded" if p_loaded else "failed")
	get_tree().quit()
