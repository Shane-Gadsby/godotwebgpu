extends Node3D
# One straight shadow edge at the middle of the screen, seen from above, for a sun, a spot and an omni light in turn, at every soft
# shadow quality (and at half and double shadow_blur), task 865. For each it prints how wide the edge is, taken from the column
# means of the shadowed picture over the unshadowed one.
# User arguments: --out=<dir> saves the shadowed pictures there.

const LIGHTS := ["sun", "spot", "omni"]
# [quality, shadow_blur]
const CONFIGS := [[0, 1.0], [1, 1.0], [2, 1.0], [3, 1.0], [4, 1.0], [5, 1.0], [2, 2.0], [2, 0.5]]
const HALF_WINDOW := 250

var camera: Camera3D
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
	camera.fov = 19.0 # About 4 m of ground in the frame's height.
	camera.position = Vector3(0, 12, 0)
	camera.rotation_degrees = Vector3(-90, 0, 0)
	add_child(camera)

	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.8, 0.8, 0.8)
	material.metallic_specular = 0.0
	material.roughness = 1.0
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(20, 20)
	ground.mesh = plane
	ground.material_override = material
	add_child(ground)

	# Its right edge at (-1.5, 1.5): from (-3, 3), and at 45 degrees, the shadow's edge falls on x = 0.
	var wall := MeshInstance3D.new()
	var box := BoxMesh.new()
	box.size = Vector3(1.5, 0.02, 12)
	wall.mesh = box
	wall.position = Vector3(-2.25, 1.5, 0)
	wall.material_override = material
	wall.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_DOUBLE_SIDED
	add_child(wall)

	var viewport := get_viewport()
	viewport.positional_shadow_atlas_size = 512
	viewport.positional_shadow_atlas_16_bits = false
	viewport.positional_shadow_atlas_quad_0 = Viewport.SHADOW_ATLAS_QUADRANT_SUBDIV_1
	viewport.positional_shadow_atlas_quad_1 = Viewport.SHADOW_ATLAS_QUADRANT_SUBDIV_1
	_run.call_deferred()


func _make_light(kind: String) -> Light3D:
	var light: Light3D
	match kind:
		"sun":
			var sun := DirectionalLight3D.new()
			sun.directional_shadow_mode = DirectionalLight3D.SHADOW_ORTHOGONAL
			sun.directional_shadow_max_distance = 20.0
			light = sun
		"spot":
			var spot := SpotLight3D.new()
			spot.spot_range = 10.0
			spot.spot_angle = 45.0
			light = spot
		"omni":
			var omni := OmniLight3D.new()
			omni.omni_range = 10.0
			omni.omni_shadow_mode = OmniLight3D.SHADOW_CUBE
			light = omni
	add_child(light)
	light.position = Vector3(-3, 3, 0)
	light.look_at(Vector3(0, 0, 0))
	return light


func _picture(frames: int) -> Image:
	for i in frames:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	return get_viewport().get_texture().get_image()


func _profile(image: Image) -> PackedFloat64Array:
	var columns := PackedFloat64Array()
	var middle := image.get_width() / 2
	for x in range(middle - HALF_WINDOW, middle + HALF_WINDOW + 1):
		var sum := 0.0
		for y in range(image.get_height() / 4, image.get_height() * 3 / 4):
			sum += image.get_pixel(x, y).srgb_to_linear().r
		columns.append(sum)
	return columns


func _run() -> void:
	for kind in LIGHTS:
		var light := _make_light(kind)
		light.shadow_enabled = false
		var lit := _profile(await _picture(8))
		light.shadow_enabled = true
		for config in CONFIGS:
			RenderingServer.directional_soft_shadow_filter_set_quality(config[0])
			RenderingServer.positional_soft_shadow_filter_set_quality(config[0])
			light.shadow_blur = config[1]
			var image := await _picture(8)
			if out != "":
				image.save_png("%s/%s_q%d_blur%s.png" % [out, kind, config[0], str(config[1])])
			var shadowed := _profile(image)
			var coverage := PackedFloat64Array()
			for i in shadowed.size():
				coverage.append(shadowed[i] / maxf(lit[i], 0.000001))
			var low := 0.0
			var high := 0.0
			for i in 10:
				low += coverage[i] / 10.0
				high += coverage[coverage.size() - 1 - i] / 10.0
			# The sum of n (1 - n) over the normalised coverage n: nothing where the ground is fully lit or fully shadowed, so it
			# grows with the edge's width, and with acne.
			var width := 0.0
			for value in coverage:
				var n := clampf((value - low) / maxf(high - low, 0.001), 0.0, 1.0)
				width += n * (1.0 - n)
			print("edge %s q%d blur%s width %.2f levels %.3f %.3f" % [kind, config[0], str(config[1]), width, low, high])
		light.free()
	print("RESULT DONE")
	get_tree().quit()
