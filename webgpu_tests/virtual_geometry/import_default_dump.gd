# The imported dense.glb scene as text, for import_default.sh's comparison.
extends SceneTree


func _init() -> void:
	ResourceSaver.save(load("res://dense.glb"), "res://dump.tscn")
	quit()
