extends Node3D

# Takes three pictures: the light without a shadow, with a dual paraboloid shadow, and the mask of the pixels the shadow darkened.
# The mask must cover enough of the picture on both sides of the light (both paraboloid halves), and, given --reference=<mask.png>,
# match that mask (native Vulkan's). --out=<dir> saves the pictures. Prints one "RESULT PASS" or "RESULT FAIL ..." line.

const MIN_HALF_PIXELS = 400
const MAX_MISMATCH = 0.01 # Fraction of the picture.

var light: OmniLight3D


func _ready() -> void:
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color.BLACK
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.1, 0.1, 0.1)
	var world := WorldEnvironment.new()
	world.environment = environment
	add_child(world)

	# The paraboloid is bent per vertex, so the meshes are subdivided.
	var floor_mesh := PlaneMesh.new()
	floor_mesh.size = Vector2(14, 14)
	floor_mesh.subdivide_width = 96
	floor_mesh.subdivide_depth = 96
	_add_mesh(floor_mesh, Vector3.ZERO)
	var box := BoxMesh.new()
	box.subdivide_width = 8
	box.subdivide_height = 8
	box.subdivide_depth = 8
	for x in [-1.6, 1.6]:
		for z in [-1.6, 1.6]:
			_add_mesh(box, Vector3(x, 0.5, z))

	light = OmniLight3D.new()
	light.position = Vector3(0, 3, 0)
	light.omni_range = 12.0
	light.light_energy = 2.0
	light.omni_shadow_mode = OmniLight3D.SHADOW_DUAL_PARABOLOID
	add_child(light)

	var camera := Camera3D.new()
	camera.position = Vector3(0, 11, 0)
	camera.rotation_degrees = Vector3(-90, 0, 0)
	add_child(camera)

	var lit := await _shot()
	light.shadow_enabled = true
	var shadowed := await _shot()
	_finish(lit, shadowed)


func _add_mesh(p_mesh: Mesh, p_position: Vector3) -> void:
	var instance := MeshInstance3D.new()
	instance.mesh = p_mesh
	instance.position = p_position
	add_child(instance)


func _shot() -> Image:
	for i in 20:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	var image := get_viewport().get_texture().get_image()
	image.convert(Image.FORMAT_RGB8)
	image.resize(400, 300)
	return image


func _finish(p_lit: Image, p_shadowed: Image) -> void:
	var mask := Image.create_empty(400, 300, false, Image.FORMAT_L8)
	var halves := [0, 0]
	for y in 300:
		for x in 400:
			var before := p_lit.get_pixel(x, y).get_luminance()
			if before > 0.15 and p_shadowed.get_pixel(x, y).get_luminance() < before * 0.7:
				mask.set_pixel(x, y, Color.WHITE)
				halves[0 if y < 150 else 1] += 1

	var failures := PackedStringArray()
	if halves[0] < MIN_HALF_PIXELS or halves[1] < MIN_HALF_PIXELS:
		failures.append("shadowed pixels %s, each half needs %d" % [halves, MIN_HALF_PIXELS])

	var mismatch := -1.0
	for argument in OS.get_cmdline_user_args():
		if argument.begins_with("--out="):
			var out := argument.trim_prefix("--out=")
			p_lit.save_png(out.path_join("lit.png"))
			p_shadowed.save_png(out.path_join("shadowed.png"))
			mask.save_png(out.path_join("mask.png"))
		elif argument.begins_with("--reference="):
			var reference := Image.load_from_file(argument.trim_prefix("--reference="))
			var different := 0
			for y in 300:
				for x in 400:
					if (reference.get_pixel(x, y).r > 0.5) != (mask.get_pixel(x, y).r > 0.5):
						different += 1
			mismatch = different / 120000.0
			if mismatch > MAX_MISMATCH:
				failures.append("mask differs from the reference in %.2f%% of pixels" % (mismatch * 100.0))

	print("shadowed pixels top/bottom: %s, mismatch: %s" % [halves, "-" if mismatch < 0 else "%.3f%%" % (mismatch * 100.0)])
	# The web runner cannot read a file of the page, so it takes the mask from the console.
	if OS.has_feature("web"):
		print("MASK " + Marshalls.raw_to_base64(mask.save_png_to_buffer()))
	print("RESULT PASS" if failures.is_empty() else "RESULT FAIL " + "; ".join(failures))
	# The web runner takes its screenshot after the line above, with the shadow still on screen.
	if not OS.has_feature("web"):
		get_tree().quit(0 if failures.is_empty() else 1)
