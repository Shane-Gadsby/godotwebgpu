extends SceneTree
# Native runner of check.gd (see there): a window, Vulkan Forward+.


func _initialize() -> void:
	root.add_child(load("res://check.gd").new())
