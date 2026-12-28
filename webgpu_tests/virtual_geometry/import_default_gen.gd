# Writes dense.glb (an opaque sphere of 200,000 triangles) and glass.glb (the same, transparent) for import_default.sh.
extends SceneTree


func _init() -> void:
	for file in ["dense", "glass"]:
		var sphere := SphereMesh.new()
		sphere.radial_segments = 448
		sphere.rings = 223
		var mesh := ArrayMesh.new()
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, sphere.get_mesh_arrays())
		var material := StandardMaterial3D.new()
		if file == "glass":
			material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
			material.albedo_color.a = 0.5
		mesh.surface_set_material(0, material)
		mesh.resource_name = "Body"
		var root := Node3D.new()
		root.name = "Root"
		var node := MeshInstance3D.new()
		node.name = "Ball"
		node.mesh = mesh
		root.add_child(node)
		node.owner = root
		var document := GLTFDocument.new()
		var state := GLTFState.new()
		document.append_from_scene(root, state)
		document.write_to_filesystem(state, "res://%s.glb" % file)
		root.free()
	quit()
