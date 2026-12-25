extends SceneTree

# Renders one picture per case with the running renderer and saves them as <dir>/<case>.png. See run.sh.

const SIZE := 256

var out_dir: String


func _initialize() -> void:
	out_dir = OS.get_cmdline_user_args()[0]
	_run.call_deferred()


func _run() -> void:
	await _shot("hash", _quad(_material(BaseMaterial3D.TRANSPARENCY_ALPHA_HASH, false, 0.5)))
	# The same quad drawn twice from one mesh: a hash from the wrong object's position would show.
	var pair := Node3D.new()
	var mesh := _quad(_material(BaseMaterial3D.TRANSPARENCY_ALPHA_HASH, false, 0.5)).mesh
	for i in 2:
		var instance := MeshInstance3D.new()
		instance.mesh = mesh
		instance.scale = Vector3(0.5, 0.5, 0.5)
		instance.position.x = -0.5 + i
		pair.add_child(instance)
	await _shot("hash_instances", pair)

	for msaa: int in [Viewport.MSAA_DISABLED, Viewport.MSAA_4X]:
		var suffix := "_msaa" if msaa != Viewport.MSAA_DISABLED else ""
		var scissor := _material(BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR, true, 1.0)
		scissor.alpha_antialiasing_mode = BaseMaterial3D.ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE
		scissor.alpha_antialiasing_edge = 0.3
		await _shot("scissor_a2c" + suffix, _quad(scissor), msaa)
		var one := scissor.duplicate() as StandardMaterial3D
		one.alpha_antialiasing_mode = BaseMaterial3D.ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE_AND_TO_ONE
		await _shot("scissor_a2one" + suffix, _quad(one), msaa)
		var hashed := _material(BaseMaterial3D.TRANSPARENCY_ALPHA_HASH, true, 1.0)
		hashed.alpha_antialiasing_mode = BaseMaterial3D.ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE
		hashed.alpha_antialiasing_edge = 0.3
		await _shot("hash_a2c" + suffix, _quad(hashed), msaa)

	# An antialiased surface drawn before a transparent one behind it must still hide it.
	var front := _material(BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR, true, 1.0)
	front.alpha_antialiasing_mode = BaseMaterial3D.ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE
	# Priority decides the order; a negative one would sort last.
	var behind := _quad(_material(BaseMaterial3D.TRANSPARENCY_ALPHA, false, 0.8))
	behind.mesh.surface_get_material(0).render_priority = 1
	(behind.mesh as QuadMesh).material.albedo_color = Color(0.2, 0.2, 0.2, 0.8)
	behind.position.z = -0.5
	var layers := Node3D.new()
	layers.add_child(_quad(front))
	layers.add_child(behind)
	await _shot("a2c_depth", layers)

	await _shot("shadow_hash", _shadow_scene(_material(BaseMaterial3D.TRANSPARENCY_ALPHA_HASH, false, 0.5)), Viewport.MSAA_DISABLED, true)
	var scissor_aa := _material(BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR, true, 1.0)
	scissor_aa.alpha_antialiasing_mode = BaseMaterial3D.ALPHA_ANTIALIASING_ALPHA_TO_COVERAGE
	await _shot("shadow_a2c", _shadow_scene(scissor_aa), Viewport.MSAA_DISABLED, true)

	await _shot("rough_on", _rough_scene())
	RenderingServer.screen_space_roughness_limiter_set_active(false, 0.25, 0.18)
	await _shot("rough_off", _rough_scene())

	print("done %s" % RenderingServer.get_current_rendering_method())
	quit()


func _material(transparency: BaseMaterial3D.Transparency, gradient: bool, alpha: float) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.transparency = transparency
	material.albedo_color = Color(1, 1, 1, alpha)
	if gradient:
		# A soft disc: alpha 1 in the middle, 0 at the rim.
		var image := Image.create_empty(64, 64, false, Image.FORMAT_RGBA8)
		for y in 64:
			for x in 64:
				var d := Vector2(x - 31.5, y - 31.5).length() / 31.5
				image.set_pixel(x, y, Color(1, 1, 1, clampf((1.0 - d) * 2.0, 0.0, 1.0)))
		image.generate_mipmaps()
		material.albedo_texture = ImageTexture.create_from_image(image)
	return material


func _quad(material: Material) -> MeshInstance3D:
	var instance := MeshInstance3D.new()
	var mesh := QuadMesh.new()
	mesh.size = Vector2(1.9, 1.9)
	# Off the origin: on a plane through it, rounding alone decides which cell the hash reads.
	mesh.center_offset = Vector3(0.0037, 0.0029, 0.0131)
	mesh.material = material
	instance.mesh = mesh
	return instance


func _shadow_scene(material: StandardMaterial3D) -> Node3D:
	var scene := Node3D.new()
	var floor_quad := _quad(StandardMaterial3D.new())
	floor_quad.position.z = -0.3
	(floor_quad.mesh as QuadMesh).material.albedo_color = Color(0.5, 0.5, 0.5)
	scene.add_child(floor_quad)
	var caster := _quad(material)
	caster.scale = Vector3(0.6, 0.6, 0.6)
	# Only the shadow is in the picture.
	caster.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY
	scene.add_child(caster)
	var light := DirectionalLight3D.new()
	light.shadow_enabled = true
	light.rotation = Vector3(-0.6, 0.0, 0.0)
	light.directional_shadow_mode = DirectionalLight3D.SHADOW_ORTHOGONAL
	light.directional_shadow_max_distance = 10.0
	scene.add_child(light)
	return scene


func _rough_scene() -> Node3D:
	var scene := Node3D.new()
	var noise := FastNoiseLite.new()
	noise.frequency = 0.2
	var height := noise.get_image(256, 256, false, false, false)
	height.convert(Image.FORMAT_RGBA8)
	height.bump_map_to_normal_map(12.0)
	height.generate_mipmaps()
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.2, 0.2, 0.2)
	material.metallic = 0.8
	material.roughness = 0.08
	material.normal_enabled = true
	material.normal_texture = ImageTexture.create_from_image(height)
	var sphere := MeshInstance3D.new()
	var mesh := SphereMesh.new()
	mesh.radius = 0.95
	mesh.height = 1.9
	mesh.material = material
	sphere.mesh = mesh
	scene.add_child(sphere)
	var light := DirectionalLight3D.new()
	light.rotation = Vector3(-0.5, 0.5, 0.0)
	light.light_energy = 2.0
	scene.add_child(light)
	return scene


# Directional shadows do not show with an orthogonal camera this close, so those cases take a perspective one.
func _shot(case: String, scene: Node3D, msaa := Viewport.MSAA_DISABLED, perspective := false) -> void:
	var viewport := SubViewport.new()
	viewport.size = Vector2i(SIZE, SIZE)
	viewport.own_world_3d = true
	viewport.msaa_3d = msaa
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	var camera := Camera3D.new()
	if perspective:
		camera.fov = 53.13
	else:
		camera.projection = Camera3D.PROJECTION_ORTHOGONAL
		camera.size = 2.0
	camera.position.z = 2.0
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color.BLACK
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.1, 0.1, 0.1)
	environment.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	camera.environment = environment
	viewport.add_child(camera)
	viewport.add_child(scene)
	root.add_child(viewport)
	for i in 8:
		await process_frame
	await RenderingServer.frame_post_draw
	viewport.get_texture().get_image().save_png(out_dir.path_join(case + ".png"))
	viewport.queue_free()
	await process_frame
