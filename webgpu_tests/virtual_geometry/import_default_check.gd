# One line for import_default.sh: whether the imported mesh of res://<file>.glb has virtual geometry data.
extends SceneTree


func _init() -> void:
	var scene: Node = load("res://%s.glb" % OS.get_cmdline_user_args()[0]).instantiate()
	var mesh: ArrayMesh = scene.find_children("*", "MeshInstance3D", true, false)[0].mesh
	# The hash is of what a renderer without virtual geometry draws: the surface's own arrays.
	print("VGDEFAULT vg=%s arrays=%d" % [mesh.surface_has_virtual_geometry(0), hash(mesh.surface_get_arrays(0))])
	scene.free()
	quit()
