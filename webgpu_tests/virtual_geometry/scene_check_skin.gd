extends SceneTree
# Loads the imported skinned scene, poses its skeleton and draws it for a while (run.sh, "importskin"): whether its mesh has the data and
# is skinned, what the page file holds (nothing: a skinned surface keeps its data in the mesh) and that the cull drew it. Copied into the scratch project.
var frames := 0
var skeleton: Skeleton3D

func _init() -> void:
	var packed: PackedScene = load("res://skin.glb")
	var inst := packed.instantiate()
	root.add_child(inst)
	skeleton = inst.find_child("Skeleton*", true, false)
	var mi: MeshInstance3D = null
	for c in skeleton.get_children():
		if c is MeshInstance3D:
			mi = c
	var arrays := mi.mesh.surface_get_arrays(0)
	print("SKINSCENE vg=%s skinned=%s vertices=%d triangles=%d" % [mi.mesh.surface_has_virtual_geometry(0), arrays[Mesh.ARRAY_BONES] != null and arrays[Mesh.ARRAY_BONES].size() > 0, arrays[Mesh.ARRAY_VERTEX].size(), arrays[Mesh.ARRAY_INDEX].size() / 3])
	var cam := Camera3D.new()
	root.add_child(cam)
	cam.position = Vector3(0, 0, 30) # Far enough that the cull picks coarse clusters
	root.add_child(DirectionalLight3D.new())
	root.virtual_geometry_enabled = false # The first frames draw the normal path, which is what the cull is measured against
	RenderingServer.viewport_set_measure_render_time(root.get_viewport_rid(), true)

func _process(_d: float) -> bool:
	frames += 1
	skeleton.set_bone_pose_rotation(1, Quaternion(Vector3.FORWARD, 0.6 * sin(frames * 0.1)))
	if frames == 20:
		print("SKINSCENE normal_prims=%d" % RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME))
		root.virtual_geometry_enabled = true
	if frames == 40:
		print("SKINSCENE prims=%d" % RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME))
		return true
	return false
