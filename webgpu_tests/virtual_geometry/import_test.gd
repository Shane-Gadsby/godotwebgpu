extends SceneTree
# Runs the importer's path: ImporterMesh with virtual geometry on, then a save and load round trip.

func _init() -> void:
	var sphere := SphereMesh.new()
	sphere.radial_segments = 128
	sphere.rings = 64
	var arrays := sphere.get_mesh_arrays()

	var im := ImporterMesh.new()
	im.add_surface(Mesh.PRIMITIVE_TRIANGLES, arrays)
	im.set_virtual_geometry(true)
	var mesh: ArrayMesh = im.get_mesh()
	print("importer mesh has VG: ", mesh.surface_has_virtual_geometry(0), " ", mesh.surface_get_virtual_geometry_info(0))

	var no_vg := ImporterMesh.new()
	no_vg.add_surface(Mesh.PRIMITIVE_TRIANGLES, arrays)
	print("importer mesh without the option has VG: ", no_vg.get_mesh().surface_has_virtual_geometry(0))

	# Skinned and blend shaped surfaces get data too (built from the bind pose), but no page file: their data stays in the mesh.
	var skinned := ImporterMesh.new()
	var sk := arrays.duplicate()
	var bones := PackedInt32Array()
	bones.resize(sk[Mesh.ARRAY_VERTEX].size() * 4)
	var weights := PackedFloat32Array()
	weights.resize(bones.size())
	sk[Mesh.ARRAY_BONES] = bones
	sk[Mesh.ARRAY_WEIGHTS] = weights
	skinned.add_surface(Mesh.PRIMITIVE_TRIANGLES, sk)
	skinned.set_virtual_geometry(true)
	var skinned_mesh: ArrayMesh = skinned.get_mesh()
	print("skinned mesh has VG: ", skinned_mesh.surface_has_virtual_geometry(0))
	print("skinned mesh page file: ", skinned_mesh.save_virtual_geometry_pages("user://imp_skin.vgpages"))
	# A mesh with a blend shape, from a script.
	var shaped := ArrayMesh.new()
	shaped.add_blend_shape("shape")
	var shape_arrays := arrays.duplicate()
	var shape_blend := arrays.duplicate()
	shape_blend[Mesh.ARRAY_TEX_UV] = null
	shape_blend[Mesh.ARRAY_TANGENT] = null
	shape_blend[Mesh.ARRAY_INDEX] = null
	shaped.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, shape_arrays, [shape_blend])
	print("blend shaped mesh: ", shaped.generate_virtual_geometry(), " has VG: ", shaped.surface_has_virtual_geometry(0))

	ResourceSaver.save(mesh, "user://imp_test.res")
	var loaded: ArrayMesh = load("user://imp_test.res")
	print("after save and load: ", loaded.surface_has_virtual_geometry(0), " ", loaded.surface_get_virtual_geometry_info(0))
	# A page file: a mesh saved with one reads its arrays (and, when drawn, its pages) from the file, and gives back what it was
	# made from.
	var before := mesh.surface_get_arrays(0)
	var info_before := mesh.surface_get_virtual_geometry_info(0)
	print("page file saved: ", mesh.save_virtual_geometry_pages("user://imp_test.vgpages"))
	ResourceSaver.save(mesh, "user://imp_test_pf.res")
	var pf: ArrayMesh = load("user://imp_test_pf.res")
	var after := pf.surface_get_arrays(0)
	var same := pf.surface_has_virtual_geometry(0)
	for i in [Mesh.ARRAY_VERTEX, Mesh.ARRAY_NORMAL, Mesh.ARRAY_TEX_UV, Mesh.ARRAY_INDEX]:
		same = same and before[i] == after[i] and before[i].size() > 0
	print("page file mesh arrays equal: ", same)
	var info_after := pf.surface_get_virtual_geometry_info(0)
	print("page file mesh data equal: ", info_after["payload_size_in_bytes"] == info_before["payload_size_in_bytes"] and info_after["page_count"] == info_before["page_count"] and info_after["cluster_count"] == info_before["cluster_count"])
	loaded.clear_virtual_geometry()
	print("after clear: ", loaded.surface_has_virtual_geometry(0))
	quit()
