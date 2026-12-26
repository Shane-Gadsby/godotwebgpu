extends Node3D
# A box on a floor, seen from above, under a spot and an omni light in turn, from the side and from straight overhead (task 955).
# The floor is drawn as one quad and again finely subdivided. For each it prints how many floor pixels the light's shadow darkens
# (acne counts here too) and, for the light from the side, where the shadow ends past the box and how wide it is, in pixels.
# User arguments: --out=<dir> saves the pictures there.

const LIGHTS := ["spot", "omni"]
# The light's x: from the side, and straight above the box.
const PLACES := {"side": -3.0, "above": 0.0}
const FLOORS := {"quad": 0, "fine": 199}
const QUALITIES := [0, 1, 2, 3, 4, 5]
const BIASES := {"default": 1.0, "double": 2.0}

var camera: Camera3D
var ground: MeshInstance3D
var out := ""


func _ready() -> void:
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--out="):
			out = arg.trim_prefix("--out=")

	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0, 0, 0)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	env.environment.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	add_child(env)

	camera = Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = 3.0 # 240 pixels a metre.
	camera.position = Vector3(1, 8, 0)
	camera.rotation_degrees = Vector3(-90, 0, 0)
	add_child(camera)

	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.8, 0.8, 0.8)
	material.metallic_specular = 0.0
	material.roughness = 1.0
	ground = MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(20, 20)
	ground.mesh = plane
	ground.material_override = material
	add_child(ground)
	var box := MeshInstance3D.new()
	box.mesh = BoxMesh.new()
	box.position = Vector3(0, 0.5, 0)
	box.material_override = material
	add_child(box)

	# An omni light takes two slots of the RD renderers' atlas, so four slots a quadrant keeps every renderer's map the same size.
	var viewport := get_viewport()
	viewport.positional_shadow_atlas_size = 2048
	viewport.positional_shadow_atlas_16_bits = false
	viewport.positional_shadow_atlas_quad_0 = Viewport.SHADOW_ATLAS_QUADRANT_SUBDIV_4
	_run.call_deferred()


func _picture(frames: int) -> Image:
	for i in frames:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	return get_viewport().get_texture().get_image()


# How much of the unshadowed picture's light is left, over a band of pixels.
func _coverage(image: Image, lit: Image, band: Rect2i) -> float:
	var sum := 0.0
	var full := 0.0
	for y in range(band.position.y, band.end.y):
		for x in range(band.position.x, band.end.x):
			sum += image.get_pixel(x, y).srgb_to_linear().r
			full += lit.get_pixel(x, y).srgb_to_linear().r
	return sum / maxf(full, 0.000001)


func _measure(image: Image, lit: Image) -> Array:
	# The box's top covers these pixels: nothing there is floor.
	var box := Rect2i()
	box.position = Vector2i(camera.unproject_position(Vector3(-0.5, 1, -0.5)).round())
	box.end = Vector2i(camera.unproject_position(Vector3(0.5, 1, 0.5)).round())
	box = box.grow(2)
	var darkened := 0
	for y in image.get_height():
		for x in image.get_width():
			var reference := lit.get_pixel(x, y).r
			if reference > 0.05 and image.get_pixel(x, y).r < reference * 0.8 and not box.has_point(Vector2i(x, y)):
				darkened += 1
	# Where the shadow's edge is half way, in linear light, over a band of pixels: Forward+ rotates its filter per pixel.
	var middle := image.get_height() / 2
	var end := box.end.x
	for x in range(box.end.x, image.get_width()):
		if _coverage(image, lit, Rect2i(x, middle - 20, 1, 41)) < 0.5:
			end = x
	var width := 0
	for y in image.get_height():
		if _coverage(image, lit, Rect2i(780, y, 41, 1)) < 0.5:
			width += 1
	return [darkened, end, width]


func _run() -> void:
	for kind in LIGHTS:
		var light: Light3D
		if kind == "spot":
			var spot := SpotLight3D.new()
			spot.spot_range = 10.0
			spot.spot_angle = 45.0
			light = spot
		else:
			var omni := OmniLight3D.new()
			omni.omni_range = 10.0
			light = omni
		add_child(light)
		var bias := light.shadow_bias
		var normal_bias := light.shadow_normal_bias
		for place in PLACES:
			light.position = Vector3(PLACES[place], 3, 0)
			light.look_at(Vector3(0, 0, 0), Vector3(0, 0, -1))
			for floor_name in FLOORS:
				ground.mesh.subdivide_width = FLOORS[floor_name]
				ground.mesh.subdivide_depth = FLOORS[floor_name]
				light.shadow_enabled = false
				var lit := await _picture(8)
				light.shadow_enabled = true
				for bias_name in BIASES:
					light.shadow_bias = bias * BIASES[bias_name]
					light.shadow_normal_bias = normal_bias * BIASES[bias_name]
					for quality in QUALITIES:
						RenderingServer.positional_soft_shadow_filter_set_quality(quality)
						var image := await _picture(6)
						if out != "":
							image.save_png("%s/%s_%s_%s_%s_q%d.png" % [out, kind, place, floor_name, bias_name, quality])
						var result := _measure(image, lit)
						print("shadow %s %s %s %s q%d darkened %d end %d width %d" % [kind, place, floor_name, bias_name,
								quality, result[0], result[1], result[2]])
		light.free()
	print("RESULT DONE")
	get_tree().quit()
