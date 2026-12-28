extends SceneTree
# Writes the height map and the two glTF files of displacement.sh: a 2 m square of cobbles, one to be displaced and one
# left flat. Copied into the scratch project.


# Rounded stones: each cell of a jittered grid holds one, a dome that falls to the mortar at the cell's border.
func _height_map(size: int, cells: int) -> Image:
	var rng := RandomNumberGenerator.new()
	rng.seed = 1108
	var centers := {}
	var tall := {}
	for y in cells:
		for x in cells:
			centers[Vector2i(x, y)] = Vector2(x, y) + Vector2(rng.randf_range(0.25, 0.75), rng.randf_range(0.25, 0.75))
			tall[Vector2i(x, y)] = rng.randf_range(0.65, 1.0)
	var image := Image.create_empty(size, size, false, Image.FORMAT_RF)
	for py in size:
		for px in size:
			var p := Vector2(px + 0.5, py + 0.5) / size * cells
			var nearest := 10.0
			var second := 10.0
			var cell := Vector2i()
			for dy in range(-1, 2):
				for dx in range(-1, 2):
					var c := Vector2i(floori(p.x) + dx, floori(p.y) + dy)
					var w := Vector2i(posmod(c.x, cells), posmod(c.y, cells))
					var d: float = p.distance_to(centers[w] + Vector2(c - w))
					if d < nearest:
						second = nearest
						nearest = d
						cell = w
					elif d < second:
						second = d
			var edge := clampf((second - nearest) / 0.45, 0.0, 1.0)
			image.set_pixel(px, py, Color(sqrt(1.0 - (1.0 - edge) * (1.0 - edge)) * tall[cell], 0.0, 0.0))
	return image


func _init() -> void:
	var image := _height_map(512, 10)
	image.convert(Image.FORMAT_L8)
	image.save_png("res://cobbles_height.png")
	var plane := PlaneMesh.new()
	plane.size = Vector2(2, 2)
	var arrays := plane.get_mesh_arrays()
	for file in ["cobbles", "flat"]:
		var mesh := ArrayMesh.new()
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
		var material := StandardMaterial3D.new()
		material.albedo_color = Color(0.55, 0.5, 0.45)
		material.roughness = 0.9
		mesh.surface_set_material(0, material)
		mesh.resource_name = "Cobbles"
		var instance := MeshInstance3D.new()
		instance.name = "Ground"
		instance.mesh = mesh
		var scene := Node3D.new()
		scene.add_child(instance)
		instance.owner = scene
		var document := GLTFDocument.new()
		var state := GLTFState.new()
		document.append_from_scene(scene, state)
		document.write_to_filesystem(state, "res://%s.glb" % file)
		scene.free()
	quit()
