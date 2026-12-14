extends SceneTree
# Loads the imported scene and prints what the mesh of its MultiMeshInstance3D holds (run.sh's export section): the number of
# surfaces and the vertices of the first, which are 0 and 0 when the mesh could not load its arrays.
func _init() -> void:
	var packed: PackedScene = load("res://sphere.glb")
	if packed == null:
		print("VGMULTI scene=null")
		quit(1)
		return
	var inst := packed.instantiate()
	var mmi: MultiMeshInstance3D = null
	for c in inst.get_children():
		if c is MultiMeshInstance3D:
			mmi = c
	if mmi == null or mmi.multimesh == null or mmi.multimesh.mesh == null:
		print("VGMULTI scene=without a multimesh mesh")
		quit(1)
		return
	var mesh := mmi.multimesh.mesh
	var vertices := 0
	if mesh.get_surface_count() > 0:
		vertices = mesh.surface_get_arrays(0)[Mesh.ARRAY_VERTEX].size()
	print("VGMULTI surfaces=%d vertices=%d" % [mesh.get_surface_count(), vertices])
	quit()
