extends SceneTree
# The imported cloth material's base color, read back from an unshaded render of a sphere: face on it
# is the manifest's fabric color (linear), and toward the rim the "fuzz" lifts it, as Unreal's
# garment material does. Run under Xvfb (shaders do not compile headless).

const SIZE := 256

var failures := 0

func check(ok: bool, what: String) -> void:
	print(("PASS " if ok else "FAIL ") + what)
	if not ok:
		failures += 1

func _initialize() -> void:
	_run()

func _run() -> void:
	var source: ShaderMaterial = null
	for mi: MeshInstance3D in (load("res://MH/head.dna") as PackedScene).instantiate().find_children("*", "MeshInstance3D", true, false):
		for s in mi.mesh.get_surface_count():
			var mat := mi.mesh.surface_get_material(s) as ShaderMaterial
			if mat and mat.shader.resource_path.get_file().begins_with("cloth") and source == null:
				source = mat
	if source == null:
		print("SKIP the export has no clothing")
		print("DONE failures=0")
		quit()
		return

	# The importer's material with its maps taken off: only the color and the shader's own terms.
	var material := ShaderMaterial.new()
	material.shader = source.shader
	for uniform in ["fabric_color", "stitch_color"]:
		material.set_shader_parameter(uniform, source.get_shader_parameter(uniform))

	var viewport := SubViewport.new()
	viewport.size = Vector2i(SIZE, SIZE)
	viewport.own_world_3d = true
	viewport.debug_draw = Viewport.DEBUG_DRAW_UNSHADED
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(viewport)
	var camera := Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = 2.0
	camera.position = Vector3(0, 0, 3)
	viewport.add_child(camera)
	var sphere := SphereMesh.new()
	sphere.radial_segments = 128
	sphere.rings = 64
	sphere.radius = 1.0
	sphere.height = 2.0
	var instance := MeshInstance3D.new()
	instance.mesh = sphere
	instance.material_override = material
	viewport.add_child(instance)
	for i in 8:
		await process_frame
	await RenderingServer.frame_post_draw
	var image := viewport.get_texture().get_image()

	var center := image.get_pixel(SIZE / 2, SIZE / 2).srgb_to_linear().r
	var rim := image.get_pixel(SIZE / 2 + int(SIZE * 0.475), SIZE / 2).srgb_to_linear().r
	# The default garment's color in the manifest, linear: 0.590619.
	var expected: float = (source.get_shader_parameter("fabric_color") as Color).srgb_to_linear().r
	print("INFO cloth base color: face on %.3f, rim %.3f, ratio %.3f (fabric %.3f)" % [center, rim, rim / center, expected])
	check(absf(expected - 0.590619) < 0.01, "the fabric color is the manifest's linear color (%.3f)" % expected)
	check(absf(center - expected) < 0.015, "face on, the cloth shows its fabric color (%.3f)" % center)
	check(rim / center > 1.08, "toward the rim the cloth's color lifts (fuzz): %.3f" % (rim / center))
	print("DONE failures=%d" % failures)
	quit()
