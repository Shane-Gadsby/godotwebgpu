extends SceneTree
func _init() -> void:
	var s := SphereMesh.new()
	s.radial_segments = 256
	s.rings = 128
	var am := ArrayMesh.new()
	am.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, s.get_mesh_arrays())
	am.resource_name = "HeavySphere"
	var mi := MeshInstance3D.new()
	mi.name = "Sphere"
	mi.mesh = am
	var root := Node3D.new()
	root.add_child(mi)
	mi.owner = root
	var doc := GLTFDocument.new()
	var st := GLTFState.new()
	print("append ", doc.append_from_scene(root, st))
	print("write ", doc.write_to_filesystem(st, "res://sphere.glb"))
	quit()
