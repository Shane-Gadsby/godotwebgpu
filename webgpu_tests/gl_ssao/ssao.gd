extends SceneTree
# Ambient occlusion checks (task 870); see run.sh. Scene: a floor, a back wall and a box standing on the floor by the wall,
# so there are creases to occlude, open floor and silhouettes.

const SIZE := Vector2i(640, 360)

var viewport: SubViewport
var env: Environment
var sun: DirectionalLight3D
var glowing: MeshInstance3D
var checking := false
var failures := 0
var out_dir := ""


func _initialize() -> void:
	var args := OS.get_cmdline_user_args()
	if args.size() > 0:
		out_dir = args[0]
	_run()


func _run() -> void:
	checking = RenderingServer.get_current_rendering_method() == "gl_compatibility"
	viewport = SubViewport.new()
	viewport.size = SIZE
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(viewport)
	_build()
	_quality(RenderingServer.ENV_SSAO_QUALITY_MEDIUM)

	# 1. Ambient light only: the creases darken, the open floor and the sky do not.
	_ambient_only()
	var off := await _shot(false, "ambient_off")
	var on := await _shot(true, "ambient_on")
	var dark := _darkening(off, on)
	print("darkening of 255: crease floor/wall %.1f, box foot %.1f, open floor %.1f, open wall %.1f" % [dark.wall_crease, dark.box_foot, dark.open_floor, dark.open_wall])
	_check(dark.wall_crease > 6.0, "ambient: the floor/wall crease is darker")
	_check(dark.box_foot > 6.0, "ambient: the foot of the box is darker")
	_check(dark.open_floor < 3.0 and dark.open_wall < 3.0, "ambient: open floor and wall stay as they were")

	# 2. Direct light and emission are left alone.
	_direct_only()
	off = await _shot(false, "direct_off")
	on = await _shot(true, "direct_on")
	var changed := _changed(off, on, 2)
	print("direct light and emission: %d pixels change with SSAO" % changed)
	_check(changed == 0, "direct light and emission: SSAO changes no pixel")

	# 3. Each Environment setting changes the picture.
	_ambient_only()
	var base := await _shot(true, "base")
	for setting: Array in [["ssao_radius", 2.5], ["ssao_intensity", 6.0], ["ssao_power", 4.0], ["ssao_detail", 4.0],
			["ssao_horizon", 0.4], ["ssao_sharpness", 0.0]]:
		var was: Variant = env.get(setting[0])
		env.set(setting[0], setting[1])
		var image := await _shot(true, setting[0])
		env.set(setting[0], was)
		_changes(base, image, setting[0])
	# The two affects reach direct light (as Forward+ combines them, each needs the other).
	_direct_only()
	env.ssao_light_affect = 1.0
	env.ssao_ao_channel_affect = 0.0
	var affect_off := await _shot(true, "affect_0")
	env.ssao_ao_channel_affect = 1.0
	_changes(affect_off, await _shot(true, "ssao_ao_channel_affect"), "ssao_ao_channel_affect")
	env.ssao_light_affect = 0.0
	var light_off := await _shot(true, "light_0")
	env.ssao_light_affect = 1.0
	_changes(light_off, await _shot(true, "ssao_light_affect"), "ssao_light_affect")
	env.ssao_light_affect = 0.0
	env.ssao_ao_channel_affect = 0.0

	# 4. Each project setting changes the picture.
	_ambient_only()
	base = await _shot(true, "base")
	var q := RenderingServer.ENV_SSAO_QUALITY_MEDIUM
	for quality: Array in [[RenderingServer.ENV_SSAO_QUALITY_VERY_LOW, "quality very low"], [RenderingServer.ENV_SSAO_QUALITY_LOW, "quality low"],
			[RenderingServer.ENV_SSAO_QUALITY_HIGH, "quality high"], [RenderingServer.ENV_SSAO_QUALITY_ULTRA, "quality ultra"]]:
		_quality(quality[0])
		_changes(base, await _shot(true, quality[1]), quality[1])
	_quality(q, false)
	_changes(base, await _shot(true, "half_size off"), "half_size off")
	_quality(RenderingServer.ENV_SSAO_QUALITY_ULTRA, true, 0.0)
	var target_low := await _shot(true, "adaptive 0")
	_quality(RenderingServer.ENV_SSAO_QUALITY_ULTRA, true, 1.0)
	_changes(target_low, await _shot(true, "adaptive_target"), "adaptive_target")
	_quality(q, true, 0.5, 0)
	_changes(base, await _shot(true, "blur_passes 0"), "blur_passes")
	_quality(q, true, 0.5, 2, 1.0, 6.0)
	var fading := await _shot(true, "fading")
	_quality(q, true, 0.5, 2, 4.0, 6.0)
	_changes(fading, await _shot(true, "fadeout_from"), "fadeout_from")
	_quality(q, true, 0.5, 2, 1.0, 20.0)
	_changes(fading, await _shot(true, "fadeout_to"), "fadeout_to")
	_quality(q)

	# 5. With MSAA (the depth is resolved first), glow (the post pass runs) and both.
	for mode: Array in [["msaa", true, false], ["glow", false, true], ["msaa and glow", true, true]]:
		viewport.msaa_3d = Viewport.MSAA_4X if mode[1] else Viewport.MSAA_DISABLED
		env.glow_enabled = mode[2]
		off = await _shot(false, mode[0] + " off")
		on = await _shot(true, mode[0] + " on")
		dark = _darkening(off, on)
		print("%s: crease %.1f, open floor %.1f" % [mode[0], dark.wall_crease, dark.open_floor])
		_check(dark.wall_crease > 6.0 and dark.open_floor < 3.0, "%s: creases darker, open floor not" % mode[0])

	print("gl_ssao: passed" if failures == 0 else "gl_ssao: %d FAILED" % failures)
	quit(0 if failures == 0 else 1)


func _quality(quality: int, half := true, target := 0.5, blur := 2, from := 50.0, to := 300.0) -> void:
	RenderingServer.environment_set_ssao_quality(quality, half, target, blur, from, to)


func _check(ok: bool, what: String) -> void:
	if not checking:
		return
	print("  %s %s" % ["ok  " if ok else "FAIL", what])
	if not ok:
		failures += 1


func _changes(before: Image, after: Image, what: String) -> void:
	var count := _changed(before, after, 1)
	print("%s: %d pixels change" % [what, count])
	_check(count > 200, "%s changes the picture" % what)


func _changed(a: Image, b: Image, tolerance: int) -> int:
	var x := a.get_data()
	var y := b.get_data()
	var count := 0
	for i in range(0, x.size(), 4):
		if absi(x[i] - y[i]) > tolerance or absi(x[i + 1] - y[i + 1]) > tolerance or absi(x[i + 2] - y[i + 2]) > tolerance:
			count += 1
	return count


# Mean darkening (red channel, of 255) in small patches around points of the scene.
func _darkening(off: Image, on: Image) -> Dictionary:
	var camera := viewport.get_camera_3d()
	var spots := {
		wall_crease = Vector3(-1.4, 0.03, -1.47),
		box_foot = Vector3(0.0, 0.02, -0.17),
		open_floor = Vector3(-1.4, 0.0, 0.6),
		open_wall = Vector3(-1.4, 1.2, -1.5),
	}
	var result := {}
	for key: String in spots:
		var at := Vector2i(camera.unproject_position(spots[key]))
		var sum := 0.0
		for y in range(-2, 3):
			for x in range(-2, 3):
				sum += (off.get_pixel(at.x + x, at.y + y).r - on.get_pixel(at.x + x, at.y + y).r) * 255.0
		result[key] = sum / 25.0
	return result


func _shot(ssao: bool, name: String) -> Image:
	env.ssao_enabled = ssao
	for i in 4:
		await process_frame
	await RenderingServer.frame_post_draw
	var image := viewport.get_texture().get_image()
	image.convert(Image.FORMAT_RGBA8)
	if out_dir != "":
		image.save_png(out_dir.path_join(name.replace(" ", "_") + ".png"))
	return image


func _ambient_only() -> void:
	env.ambient_light_energy = 0.8
	sun.visible = false
	glowing.visible = false


func _direct_only() -> void:
	env.ambient_light_energy = 0.0
	sun.visible = true
	glowing.visible = true


func _build() -> void:
	env = Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.1, 0.15, 0.25)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(1, 1, 1)
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	var world_environment := WorldEnvironment.new()
	world_environment.environment = env
	viewport.add_child(world_environment)
	var camera := Camera3D.new()
	camera.position = Vector3(0, 1.6, 3.0)
	camera.rotation_degrees = Vector3(-22, 0, 0)
	viewport.add_child(camera)
	sun = DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-40, 20, 0)
	viewport.add_child(sun)
	_box(Vector3(0, -0.1, 0), Vector3(6, 0.2, 3))
	_box(Vector3(0, 1.0, -1.6), Vector3(6, 2.4, 0.2))
	_box(Vector3(0, 0.35, -0.55), Vector3(0.7, 0.7, 0.7))
	# A thin slat in front of the wall: a depth edge for the blur, and small detail.
	_box(Vector3(1.2, 0.6, -1.3), Vector3(0.08, 1.2, 0.08))
	# An emissive sign in the floor/wall corner.
	glowing = _box(Vector3(1.9, 0.12, -1.42), Vector3(0.6, 0.24, 0.12))
	var sign_material := StandardMaterial3D.new()
	sign_material.albedo_color = Color.BLACK
	sign_material.emission_enabled = true
	sign_material.emission = Color(1.0, 0.7, 0.2)
	glowing.material_override = sign_material


func _box(at: Vector3, size: Vector3) -> MeshInstance3D:
	var instance := MeshInstance3D.new()
	var mesh := BoxMesh.new()
	mesh.size = size
	var material := StandardMaterial3D.new()
	material.albedo_color = Color(0.8, 0.8, 0.8)
	material.roughness = 1.0
	mesh.material = material
	instance.mesh = mesh
	instance.position = at
	viewport.add_child(instance)
	return instance
