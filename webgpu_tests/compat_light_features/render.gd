extends SceneTree

# Renders one picture per case with the running renderer and saves them as <dir>/<case>.png. See run.sh.

const SIZE := 256
# The cases, in the order they are drawn. A name ending in "_off" is the control of the one before it.
const CASES := ["spot", "spot_off", "spot_shadow", "spot_shadow_off", "omni", "omni_off", "omni_shadow", "omni_shadow_off",
		"spec", "spec_off", "rows", "rows_off", "decal", "decal_off"]

var out_dir: String


func _initialize() -> void:
	out_dir = OS.get_cmdline_user_args()[0]
	_run.call_deferred()


func _run() -> void:
	for case_name: String in CASES:
		await _shot(case_name)
	print("done %s" % RenderingServer.get_current_rendering_method())
	quit()


func _shot(case_name: String) -> void:
	var viewport := SubViewport.new()
	viewport.size = Vector2i(SIZE, SIZE)
	viewport.own_world_3d = true
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(viewport)

	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color.BLACK
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	var world_environment := WorldEnvironment.new()
	world_environment.environment = environment
	viewport.add_child(world_environment)

	var on := not case_name.ends_with("_off")
	var kind := case_name.trim_suffix("_off")
	var camera := Camera3D.new()
	viewport.add_child(camera)
	camera.current = true
	camera.fov = 60.0

	var rough := 0.8
	if kind == "spec":
		rough = 0.15
	_room(viewport, rough)

	if kind.begins_with("omni"):
		camera.look_at_from_position(Vector3(1.6, 1.4, 2.4), Vector3(-0.4, 0.1, -0.6))
		var light := OmniLight3D.new()
		light.position = Vector3(-0.3, 0.7, -0.3)
		light.rotation_degrees = Vector3(20, 35, 10)
		light.omni_range = 6.0
		light.light_energy = 2.0
		light.shadow_enabled = kind == "omni_shadow"
		if on:
			light.light_projector = _panorama()
		viewport.add_child(light)
	elif kind == "spec":
		camera.look_at_from_position(Vector3(0, 0.9, 2.4), Vector3(0, -0.3, -0.3))
		var light := OmniLight3D.new()
		light.position = Vector3(0, 0.3, -1.0)
		light.omni_range = 6.0
		light.light_specular = 1.0
		if on:
			light.light_specular_size = 0.6
		viewport.add_child(light)
		var spot := SpotLight3D.new()
		spot.position = Vector3(0.9, 0.3, -1.0)
		spot.rotation_degrees = Vector3(-20, 0, 0)
		spot.spot_angle = 60.0
		spot.spot_range = 6.0
		spot.light_specular = 1.0
		spot.light_specular_size = light.light_specular_size
		viewport.add_child(spot)
	elif kind == "rows":
		camera.look_at_from_position(Vector3(0, 1.2, 2.6), Vector3(0, -0.3, -0.2))
		var attributes := CameraAttributesPractical.new()
		attributes.rolling_shutter_enabled = true
		attributes.rolling_shutter_readout_time = 20.0
		attributes.exposure_shutter_angle = 4.0
		camera.attributes = attributes
		for x: float in [-0.8, 0.8]:
			var light: Light3D = OmniLight3D.new() if x < 0 else SpotLight3D.new()
			light.position = Vector3(x, 1.2, 0.0)
			if light is SpotLight3D:
				light.rotation_degrees = Vector3(-90, 0, 0)
				light.spot_angle = 55.0
				light.spot_range = 5.0
			else:
				light.omni_range = 4.0
			if on:
				light.flicker_frequency = Light3D.FLICKER_CUSTOM
				light.flicker_custom_frequency = 150.0
				light.flicker_depth = 1.0
				light.flicker_phase = 30.0
			viewport.add_child(light)
	else:
		camera.look_at_from_position(Vector3(0.3, 1.6, 2.2), Vector3(0, -0.8, -0.3))
		var light := SpotLight3D.new()
		# Tilted and rolled, so that a mirrored or turned texture shows.
		light.position = Vector3(0.5, 1.0, 0.6)
		light.look_at_from_position(light.position, Vector3(-0.1, -1.0, -0.4))
		light.rotate_object_local(Vector3.BACK, 0.5)
		light.spot_angle = 35.0
		light.spot_range = 7.0
		light.light_energy = 2.0
		light.shadow_enabled = kind == "spot_shadow"
		# The decal cases keep the projector in both, and the control leaves the decal out.
		if on or kind == "decal":
			light.light_projector = _checker()
		viewport.add_child(light)
		if kind == "decal" and on:
			var decal := Decal.new()
			decal.size = Vector3(1.2, 1.0, 1.2)
			decal.position = Vector3(-0.3, -1.0, -0.2)
			decal.texture_albedo = _solid_checker()
			viewport.add_child(decal)

	for i in 8:
		await process_frame
	await RenderingServer.frame_post_draw
	viewport.get_texture().get_image().save_png(out_dir.path_join(case_name + ".png"))
	print("programs %s %d %d %d" % [case_name,
			Performance.get_monitor(Performance.PIPELINE_COMPILATIONS_SURFACE),
			Performance.get_monitor(Performance.PIPELINE_COMPILATIONS_DRAW),
			Performance.get_monitor(Performance.PIPELINE_COMPILATIONS_SPECIALIZATION)])
	viewport.queue_free()
	await process_frame


# A floor, two walls and a block to cast a shadow, seen from inside.
func _room(parent: Node, roughness: float) -> void:
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.6, 0.6, 0.6)
	material.roughness = roughness
	for part: Array in [[Vector3(5, 0.2, 5), Vector3(0, -1.1, 0)], [Vector3(5, 3, 0.2), Vector3(0, 0.4, -1.8)],
			[Vector3(0.2, 3, 5), Vector3(-1.8, 0.4, 0)], [Vector3(0.35, 0.35, 0.35), Vector3(0.1, -0.5, -0.3)]]:
		var mesh := BoxMesh.new()
		mesh.size = part[0]
		mesh.material = material
		var instance := MeshInstance3D.new()
		instance.mesh = mesh
		instance.position = part[1]
		parent.add_child(instance)


# Four colours, one per quadrant, with a grid: any flip, turn or offset shows.
func _checker() -> ImageTexture:
	var image := Image.create(256, 256, false, Image.FORMAT_RGBA8)
	for y in 256:
		for x in 256:
			var color := Color.RED if x < 128 else Color.GREEN
			if y >= 128:
				color = Color.BLUE if x < 128 else Color.WHITE
			if (x / 32 + y / 32) % 2 == 1:
				color = color.darkened(0.65)
			image.set_pixel(x, y, color)
	image.generate_mipmaps()
	return ImageTexture.create_from_image(image)


func _solid_checker() -> ImageTexture:
	var image := Image.create(64, 64, false, Image.FORMAT_RGBA8)
	for y in 64:
		for x in 64:
			image.set_pixel(x, y, Color.YELLOW if (x / 16 + y / 16) % 2 == 0 else Color.PURPLE)
	image.generate_mipmaps()
	return ImageTexture.create_from_image(image)


func _panorama() -> ImageTexture:
	var image := Image.create(512, 256, false, Image.FORMAT_RGBA8)
	for y in 256:
		for x in 512:
			var color := Color.from_hsv(float(x) / 512.0, 0.9, 1.0)
			if y >= 128:
				color = color.lerp(Color.WHITE, 0.5)
			if (x / 32 + y / 32) % 2 == 1:
				color = color.darkened(0.65)
			image.set_pixel(x, y, color)
	image.generate_mipmaps()
	return ImageTexture.create_from_image(image)
