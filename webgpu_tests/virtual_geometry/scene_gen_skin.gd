extends SceneTree
# Writes skin.glb: a skinned capsule on a two bone skeleton (run.sh, "importskin"). Copied into the scratch project.
func _init() -> void:
	var cap := CapsuleMesh.new()
	cap.radius = 0.3
	cap.height = 2.0
	cap.radial_segments = 96
	cap.rings = 48
	var arrays := cap.get_mesh_arrays()
	var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var bones := PackedInt32Array()
	var weights := PackedFloat32Array()
	bones.resize(verts.size() * 4)
	weights.resize(verts.size() * 4)
	for i in verts.size():
		var w := clampf((verts[i].y + 1.0) * 0.5, 0.0, 1.0)
		bones[i * 4] = 0
		bones[i * 4 + 1] = 1
		weights[i * 4] = 1.0 - w
		weights[i * 4 + 1] = w
	arrays[Mesh.ARRAY_BONES] = bones
	arrays[Mesh.ARRAY_WEIGHTS] = weights
	var am := ArrayMesh.new()
	am.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	am.resource_name = "SkinBody"
	var root := Node3D.new()
	var sk := Skeleton3D.new()
	sk.name = "Skeleton"
	root.add_child(sk)
	sk.owner = root
	sk.add_bone("lower")
	sk.add_bone("upper")
	sk.set_bone_parent(1, 0)
	sk.set_bone_rest(0, Transform3D(Basis(), Vector3(0, -1, 0)))
	sk.set_bone_rest(1, Transform3D(Basis(), Vector3(0, 1, 0)))
	sk.reset_bone_poses()
	var skin := Skin.new()
	skin.add_bind(0, Transform3D(Basis(), Vector3(0, 1, 0)))
	skin.add_bind(1, Transform3D(Basis(), Vector3(0, 0, 0)))
	var mi := MeshInstance3D.new()
	mi.name = "Body"
	mi.mesh = am
	mi.skin = skin
	sk.add_child(mi)
	mi.owner = root
	mi.skeleton = NodePath("..")
	var doc := GLTFDocument.new()
	var st := GLTFState.new()
	print("append ", doc.append_from_scene(root, st))
	print("write ", doc.write_to_filesystem(st, "res://skin.glb"))
	quit()
