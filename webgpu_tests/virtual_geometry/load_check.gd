extends SceneTree
# Loads the imported scene and prints what its mesh holds (run.sh, "headless" and "export"): whether it has virtual geometry data and
# hashes of its arrays, which come out of the page file or out of the resource whichever way it was imported and exported. Copied into the scratch project.
func _init() -> void:
	var packed: PackedScene = load("res://sphere.glb")
	if packed == null:
		print("VGLOAD scene=null")
		quit(1)
		return
	var inst := packed.instantiate()
	var mi: MeshInstance3D = null
	for c in inst.get_children():
		if c is MeshInstance3D:
			mi = c
	if mi == null or mi.mesh.get_surface_count() == 0:
		print("VGLOAD scene=without a mesh surface")
		quit(1)
		return
	var arrays := mi.mesh.surface_get_arrays(0)
	print("VGLOAD vg=%s vertices=%d indices=%d vhash=%d nhash=%d ihash=%d bhash=%d" % [mi.mesh.surface_has_virtual_geometry(0), arrays[Mesh.ARRAY_VERTEX].size(), arrays[Mesh.ARRAY_INDEX].size(), hash(arrays[Mesh.ARRAY_VERTEX]), hash(arrays[Mesh.ARRAY_NORMAL]), hash(arrays[Mesh.ARRAY_INDEX]), hash(RenderingServer.mesh_surface_get_virtual_geometry(mi.mesh.get_rid(), 0))])
	quit()
