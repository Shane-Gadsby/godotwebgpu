extends SceneTree
# Loads the imported scene, draws it for a while and prints what the streaming read from the page file (run.sh, "importscene"). Copied into the scratch project.
var frames := 0

func _init() -> void:
	var packed: PackedScene = load("res://sphere.glb")
	var inst := packed.instantiate()
	root.add_child(inst)
	var mi: MeshInstance3D = null
	for c in inst.get_children():
		if c is MeshInstance3D:
			mi = c
	print("mesh has VG: ", mi.mesh.surface_has_virtual_geometry(0))
	# Asking whether a surface has the data must not read it: the data of a mesh in a page file is read out of the file for a copy.
	var t0 := Time.get_ticks_usec()
	for i in 2000:
		mi.mesh.surface_has_virtual_geometry(0)
	print("HASVG usec_per_call=%.2f" % ((Time.get_ticks_usec() - t0) / 2000.0))
	# The arrays come out of the page file (or the resource) whichever way the mesh was loaded.
	var arrays := mi.mesh.surface_get_arrays(0)
	print("mesh arrays: vertices=%d indices=%d" % [arrays[Mesh.ARRAY_VERTEX].size(), arrays[Mesh.ARRAY_INDEX].size()])
	var cam := Camera3D.new()
	root.add_child(cam)
	cam.position = Vector3(0, 0, 3)
	root.add_child(DirectionalLight3D.new())

func _process(_d: float) -> bool:
	frames += 1
	if frames == 40:
		var info := RenderingServer.virtual_geometry_get_streaming_info()
		print("INFO disk_reads=%d resident=%d failures=%d no_buffers=%d" % [info.get("disk_reads", 0), info.get("resident_pages", 0), info.get("disk_failures", 0), info.get("surfaces_without_buffers", 0)])
		return true
	return false
