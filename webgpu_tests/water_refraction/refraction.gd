extends SceneTree
# Native runner of refraction_core.gd (see there): a window, Vulkan Forward+.


func _initialize() -> void:
	root.add_child(load("res://refraction_core.gd").new())
