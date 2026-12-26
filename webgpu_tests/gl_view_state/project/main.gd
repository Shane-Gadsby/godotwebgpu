extends Node3D
# Compatibility renderer, task 869: what one view leaves behind must not reach another. Views are SubViewports on one world,
# read back and compared with Forward+, which `-- --write` records into ref.json.
#
#   -- --cases=a,b   which cases (default: all)     --write   record the reference     --ref=<file>     compare with it
#
# Project settings the cases rest on come from override.cfg (see ../run.sh).

const SIZE := 256
# Largest difference from the reference, in steps of 255 per channel.
const TOLERANCE := 8
# Compatibility adds its shadow passes after encoding to sRGB, so two of them on one surface come out brighter.
const SHADOWED_TOLERANCE := 12

var failed := false
var writing := false
var reference := {}
var stage: Node3D
var environment: Environment


func _ready() -> void:
	get_viewport().disable_3d = true
	var cases := "lights,shadowed_lights,probe_sun,probe_omni,decals"
	var ref_path := "res://ref.json"
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--cases="):
			cases = arg.trim_prefix("--cases=")
		elif arg.begins_with("--ref="):
			ref_path = arg.trim_prefix("--ref=")
		elif arg == "--write":
			writing = true
	if not writing:
		reference = JSON.parse_string(FileAccess.get_file_as_string(ref_path))
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color.BLACK
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	environment = env.environment
	add_child(env)
	for case in cases.split(",", false):
		stage = Node3D.new()
		add_child(stage)
		await call("case_" + case)
		stage.queue_free()
		await frames(3)
	if writing:
		FileAccess.open(ref_path, FileAccess.WRITE).store_string(JSON.stringify(reference, "\t"))
	print("RESULT ", "FAIL" if failed else "PASS")
	get_tree().quit(1 if failed else 0)


func frames(n: int) -> void:
	for i in n:
		await get_tree().process_frame
		await RenderingServer.frame_post_draw


func view(at: Vector3, size: float, rotation := Vector3(-PI / 2, 0, 0)) -> SubViewport:
	var vp := SubViewport.new()
	vp.size = Vector2i(SIZE, SIZE)
	vp.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	vp.positional_shadow_atlas_size = 2048
	stage.add_child(vp)
	var camera := Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = size
	camera.position = at
	camera.rotation = rotation
	camera.current = true
	vp.add_child(camera)
	return vp


func draws(vp: SubViewport) -> int:
	return RenderingServer.viewport_get_render_info(vp.get_viewport_rid(),
			RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME)


# Reads the view's pixels at world positions and records or checks them.
func check(what: String, vp: SubViewport, points: Array) -> void:
	var image := vp.get_texture().get_image()
	image.save_png("user://%s%s.png" % [what, "_ref" if writing else ""])
	var camera := vp.get_camera_3d()
	var values := []
	for p in points:
		var c := image.get_pixelv(Vector2i(camera.unproject_position(p)))
		values.append([c.r8, c.g8, c.b8])
	if writing:
		reference[what] = values
		print("reference %s: %s" % [what, values])
		return
	var worst := 0
	for i in values.size():
		for channel in 3:
			worst = maxi(worst, absi(values[i][channel] - int(reference[what][i][channel])))
	var ok := worst <= (SHADOWED_TOLERANCE if what.begins_with("shadowed") else TOLERANCE)
	failed = failed or not ok
	print("check %s: %s (off by %d; %s, Forward+ %s; %d draws)" % [what, "ok" if ok else "BAD", worst, values, reference[what], draws(vp)])


func plane(size: Vector2, at: Vector3, colour := Color(0.5, 0.5, 0.5)) -> MeshInstance3D:
	var m := MeshInstance3D.new()
	m.mesh = PlaneMesh.new()
	m.mesh.size = size
	m.position = at
	var mat := StandardMaterial3D.new()
	mat.albedo_color = colour
	m.material_override = mat
	m.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	stage.add_child(m)
	return m


# Three lamps with room for two in the buffers, and two floor strips each reached by two of them. Each view leaves out the
# lamp at its far end. Forward+ has no such limit, so its reference hides the lamp the view leaves out.
func two_views_three_lamps(name_: String, shadow: bool) -> void:
	for x in [-1.5, 1.5]:
		plane(Vector2(0.8, 2), Vector3(x, 0, 0))
	var lamps: Array[OmniLight3D] = []
	for lamp in [[-3.0, Color(1, 0.3, 0.3)], [0.0, Color(0.3, 1, 0.3)], [3.0, Color(0.3, 0.3, 1)]]:
		var l := OmniLight3D.new()
		l.position = Vector3(lamp[0], 1.0, 0)
		l.light_color = lamp[1]
		l.omni_range = 4.0
		l.light_energy = 0.7
		l.shadow_enabled = shadow
		stage.add_child(l)
		lamps.append(l)
	# By distance the first view holds the left and middle lamps, the second the middle and right ones.
	var views := [view(Vector3(-3, 6, 0), 12.0), view(Vector3(1, 6, 0), 12.0)]
	var left_out := [2, 0]
	var points := [Vector3(-1.5, 0, 0), Vector3(1.5, 0, 0)]
	if writing:
		for i in 2:
			for j in 2:
				views[j].render_target_update_mode = SubViewport.UPDATE_ALWAYS if i == j else SubViewport.UPDATE_DISABLED
			for j in 3:
				lamps[j].visible = j != left_out[i]
			await frames(8)
			check("%s_view%d" % [name_, i], views[i], points)
	else:
		await frames(8)
		for i in 2:
			check("%s_view%d" % [name_, i], views[i], points)
			# Two passes either way: since 845 the base pass draws one shadowed lamp, so a shadowed strip needs no extra pass.
			var passes := 2
			var ok := draws(views[i]) == passes
			failed = failed or not ok
			print("check %s_view%d draws: %s (%d, %d expected)" % [name_, i, "ok" if ok else "BAD", draws(views[i]), passes])


func case_lights() -> void:
	await two_views_three_lamps("lights", false)


func case_shadowed_lights() -> void:
	await two_views_three_lamps("shadowed_lights", true)


# A mirror at 45 degrees shows the floor under it through a probe with its default settings, so without shadows. A blocker only
# the light sees hangs over that floor: the view's shadows must not turn up in the reflection.
func probe_mirror(name_: String, light: Light3D) -> void:
	# Without ambient light the Compatibility renderer darkens every reflection away, probe or not.
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.ambient_light_color = Color(0.3, 0.3, 0.3)
	var mirror := plane(Vector2(2, 2), Vector3.ZERO)
	mirror.rotation = Vector3(PI * 3 / 4, 0, 0) # Faces +Z and down.
	mirror.layers = 2
	mirror.material_override.albedo_color = Color.WHITE
	mirror.material_override.metallic = 1.0
	mirror.material_override.roughness = 0.0
	plane(Vector2(12, 12), Vector3(0, -3, 0))
	light.shadow_enabled = true
	stage.add_child(light)
	var blocker := plane(Vector2(1.5, 1.5), Vector3(0, -1.5, 0))
	blocker.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY
	blocker.material_override.cull_mode = BaseMaterial3D.CULL_DISABLED
	blocker.layers = 2
	var probe := ReflectionProbe.new()
	probe.size = Vector3(16, 8, 16)
	probe.cull_mask = 1
	var vp := view(Vector3(0, 0, 6), 8.0, Vector3.ZERO)
	# Captured once the view has drawn its own shadows, which is what it must not pick up.
	await frames(5)
	stage.add_child(probe)
	await frames(30)
	check(name_, vp, [Vector3(0, 0, 0), Vector3(0.2, 0.1, -0.1)])
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED


func case_probe_sun() -> void:
	var sun := DirectionalLight3D.new()
	sun.rotation = Vector3(-PI / 2, 0, 0)
	await probe_mirror("probe_sun", sun)


func case_probe_omni() -> void:
	var lamp := OmniLight3D.new()
	lamp.position = Vector3(0, -0.5, 0)
	lamp.omni_range = 8.0
	await probe_mirror("probe_omni", lamp)


# Two views from one place of a floor with two decals. The second view's camera leaves out the red one's layer, as split
# screen does, and must show only the blue one.
func case_decals() -> void:
	plane(Vector2(6, 4), Vector3.ZERO)
	var light := DirectionalLight3D.new()
	light.rotation = Vector3(-PI / 2, 0, 0)
	stage.add_child(light)
	for side in [[-1.5, Color(1, 0, 0)], [1.5, Color(0, 0, 1)]]:
		var image := Image.create(4, 4, false, Image.FORMAT_RGBA8)
		image.fill(side[1])
		var decal := Decal.new()
		decal.size = Vector3(2, 1, 2)
		decal.position = Vector3(side[0], 0, 0)
		decal.texture_albedo = ImageTexture.create_from_image(image)
		decal.albedo_mix = 0.5
		if side[0] < 0:
			decal.layers = 4
		stage.add_child(decal)
	# The near view is nearer the blue decal, so the red one has the second place in its buffer.
	# A view without the red decal on both sides of the one with it, so that one follows it whatever order they are drawn in.
	# The view with it is nearer the blue decal, so the red one has the second place in its buffer.
	var views := [view(Vector3(1.5, 5, 0), 8.0), view(Vector3(1.5, 5, 0), 8.0), view(Vector3(1.5, 5, 0), 8.0)]
	for i in [0, 2]:
		views[i].get_camera_3d().cull_mask = 0xFFFFF & ~4
	var points := [Vector3(-1.5, 0, 0), Vector3(0, 0, 0), Vector3(1.5, 0, 0)]
	if writing:
		for i in 3:
			for j in 3:
				views[j].render_target_update_mode = SubViewport.UPDATE_ALWAYS if i == j else SubViewport.UPDATE_DISABLED
			await frames(8)
			check("decals_view%d" % i, views[i], points)
	else:
		await frames(8)
		for i in 3:
			check("decals_view%d" % i, views[i], points)
