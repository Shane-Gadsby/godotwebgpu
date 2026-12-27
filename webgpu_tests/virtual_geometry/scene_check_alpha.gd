extends SceneTree
# A dense bumpy ball with alpha scissor and alpha antialiasing, seen from far enough that the cull would pick coarse clusters:
# the frame without virtual geometry against the frame with it (run.sh, "alpha"). Such a surface takes its depth from the
# prepass and its colour from the alpha pass, so the two must draw the same triangles.
var frames := 0
var mesh: ArrayMesh
var normal_shot: Image

func _init() -> void:
	var sphere := SphereMesh.new()
	sphere.radial_segments = 192
	sphere.rings = 96
	var arrays := sphere.get_mesh_arrays()
	var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	for i in vertices.size():
		var v := vertices[i]
		vertices[i] = v * (1.0 + 0.04 * sin(v.x * 23.0) * sin(v.y * 29.0) * sin(v.z * 31.0))
	arrays[Mesh.ARRAY_VERTEX] = vertices
	mesh = ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	var material := StandardMaterial3D.new()
	material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
	material.alpha_antialiasing_mode = BaseMaterial3D.ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE
	mesh.surface_set_material(0, material)
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	root.add_child(instance)
	var camera := Camera3D.new()
	camera.position = Vector3(0, 0, 5)
	root.add_child(camera)
	var light := DirectionalLight3D.new()
	light.rotation = Vector3(-0.6, 0.5, 0)
	root.add_child(light)

func _process(_delta: float) -> bool:
	frames += 1
	if frames == 20:
		normal_shot = root.get_texture().get_image()
		mesh.generate_virtual_geometry()
		root.virtual_geometry_enabled = true
	if frames == 60:
		var shot := root.get_texture().get_image()
		var diff := 0
		for y in shot.get_height():
			for x in shot.get_width():
				var a := shot.get_pixel(x, y)
				var b := normal_shot.get_pixel(x, y)
				if absf(a.r - b.r) + absf(a.g - b.g) + absf(a.b - b.b) > 0.15:
					diff += 1
		print("VGALPHA diff=%d" % diff)
		return true
	return false
