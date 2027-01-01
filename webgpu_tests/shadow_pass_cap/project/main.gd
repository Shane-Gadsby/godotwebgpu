extends Node3D
# Compatibility renderer, task 846: draw calls a frame (every additive light pass is one) and the pixels they make.
# Pass `-- --cases=a,b` to choose the cases; the project settings they rest on come from override.cfg (see ../run.sh).

var failed := false
var camera: Camera3D
var stage: Node3D


func _ready() -> void:
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color.BLACK
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	add_child(env)
	camera = Camera3D.new()
	add_child(camera)
	var cap: int = ProjectSettings.get_setting("rendering/limits/opengl/max_shadowed_lights_per_object", -1)
	var cases := "floor,sun_mask,shadow_fade" # What a web export runs, which takes no arguments.
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--cases="):
			cases = arg.trim_prefix("--cases=")
	for case in cases.split(",", false):
		stage = Node3D.new()
		add_child(stage)
		await call("case_" + case, cap)
		stage.queue_free()
		await frames(2)
	print("RESULT ", "FAIL" if failed else "PASS")
	get_tree().quit(1 if failed else 0)


func frames(n: int) -> void:
	for i in n:
		await get_tree().process_frame
		await RenderingServer.frame_post_draw


func expect(what: String, ok: bool, detail: String) -> void:
	print("check %s: %s (%s)" % [what, "ok" if ok else "BAD", detail])
	failed = failed or not ok


func draws() -> int:
	return RenderingServer.viewport_get_render_info(get_viewport().get_viewport_rid(),
			RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME)


func brightness(at: Vector3) -> float:
	var image := get_viewport().get_texture().get_image()
	return image.get_pixelv(Vector2i(camera.unproject_position(at))).get_luminance()


func top_down(height: float, size: float) -> void:
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = size
	camera.position = Vector3(0, height, 0)
	camera.rotation = Vector3(-PI / 2, 0, 0)


# A per-vertex lit surface keeps one pass for every shadowed light (task 845 lights per-pixel ones in the base pass), so draw
# calls still count the lights that have a shadow.
func plane(size: Vector2, at: Vector3, per_vertex := false) -> MeshInstance3D:
	var m := MeshInstance3D.new()
	m.mesh = PlaneMesh.new()
	m.mesh.size = size
	m.position = at
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.5, 0.5, 0.5)
	if per_vertex:
		mat.shading_mode = BaseMaterial3D.SHADING_MODE_PER_VERTEX
		m.mesh.subdivide_width = 63
		m.mesh.subdivide_depth = 63
	m.material_override = mat
	m.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	stage.add_child(m)
	return m


func spot(at: Vector3, shadow := true) -> SpotLight3D:
	var l := SpotLight3D.new()
	l.position = at
	l.rotation = Vector3(-PI / 2, 0, 0)
	l.spot_range = 10.0
	l.spot_angle = 50.0
	l.shadow_enabled = shadow
	stage.add_child(l)
	return l


func sun(mask := 0xFFFFF) -> DirectionalLight3D:
	var l := DirectionalLight3D.new()
	l.rotation = Vector3(-PI / 2, 0, 0)
	l.light_energy = 0.1
	l.light_cull_mask = mask
	l.shadow_enabled = true
	stage.add_child(l)
	return l


# A floor under eight shadowed lamps and a sun: one pass per lamp up to the cap, then one for the sun.
func case_floor(cap: int) -> void:
	top_down(8.0, 8.0)
	plane(Vector2(8, 8), Vector3.ZERO, true)
	for i in 8:
		spot(Vector3(cos(i * TAU / 8), 4.0, sin(i * TAU / 8)) * Vector3(2, 1, 2))
	sun()
	await frames(8)
	var passes := (mini(cap, 8) if cap >= 0 else 8) + 1
	expect("floor passes", draws() == passes and cap >= 0, "%d draws, %d expected, cap %d" % [draws(), passes, cap])


# With a cap of 1 the lamp nearest the object keeps its shadow and the other one still lights the floor, unshadowed.
func case_nearest_shadow(cap: int) -> void:
	top_down(12.0, 8.0)
	plane(Vector2(12, 6), Vector3.ZERO)
	for side in [[1.0, 6.0], [-1.0, 3.0]]: # The far lamp arrives first.
		var x: float = side[0] * 3.0
		spot(Vector3(x, side[1], 0))
		# The blocker casts its shadow without being drawn.
		var blocker := plane(Vector2(0.8, 0.8), Vector3(x, 1.5, 0))
		blocker.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_SHADOWS_ONLY
		blocker.material_override.cull_mode = BaseMaterial3D.CULL_DISABLED
	await frames(8)
	get_viewport().get_texture().get_image().save_png("user://nearest_shadow.png")
	var near_shadow := brightness(Vector3(-3, 0, 0))
	var near_lit := brightness(Vector3(-3, 0, 1.2))
	var far_under := brightness(Vector3(3, 0, 0))
	var far_lit := brightness(Vector3(3, 0, 1.2))
	expect("nearest lamp keeps its shadow", cap == 1 and near_shadow < near_lit * 0.3, "under %.3f, beside %.3f" % [near_shadow, near_lit])
	expect("lamp past the cap lights unshadowed", far_under > far_lit * 0.8 and far_lit > 0.02, "under %.3f, beside %.3f" % [far_under, far_lit])
	expect("one pass", draws() == 1, "%d draws" % draws())


# A shadowed sun whose cull mask leaves the floor out adds no pass to it; one that takes it in still lights it.
func case_sun_mask(_cap: int) -> void:
	top_down(8.0, 8.0)
	plane(Vector2(4, 4), Vector3.ZERO, true)
	spot(Vector3(0, 3, 0))
	var excluded := sun(2)
	await frames(8)
	var lamp_only := brightness(Vector3.ZERO)
	expect("excluded sun draws nothing", draws() == 1, "%d draws" % draws())
	var included := sun()
	included.light_energy = 0.3
	await frames(8)
	expect("included sun still lights", brightness(Vector3.ZERO) > lamp_only + 0.02, "%.3f, lamp only %.3f" % [brightness(Vector3.ZERO), lamp_only])
	excluded.queue_free()


# Lamps whose shadows have faded out go back into the base pass, also after they had a shadow.
func case_shadow_fade(_cap: int) -> void:
	top_down(3.0, 8.0)
	plane(Vector2(8, 8), Vector3.ZERO, true)
	for x in [-1.0, 1.0]:
		var l := spot(Vector3(x, 1, 0))
		l.distance_fade_enabled = true
		l.distance_fade_begin = 1000.0
		l.distance_fade_shadow = 10.0
		l.distance_fade_length = 1.0
	await frames(8)
	expect("shadowed in range", draws() == 2, "%d draws" % draws())
	camera.position.y = 30.0
	await frames(8)
	expect("faded shadows cost no pass", draws() == 1, "%d draws" % draws())
	expect("faded lamps still light", brightness(Vector3(1, 0, 0)) > 0.05, "%.3f" % brightness(Vector3(1, 0, 0)))


# Over max_renderable_lights (2 here) the lamps nearest the camera are kept, whichever came first.
func case_nearest_lights(_cap: int) -> void:
	camera.projection = Camera3D.PROJECTION_PERSPECTIVE
	camera.fov = 90.0
	camera.position = Vector3(8, 9, 0)
	camera.rotation = Vector3(-PI / 2, 0, 0)
	for i in 6: # x = -7.5 to 7.5: each tile has its own lamp.
		var x := -7.5 + 3.0 * i
		plane(Vector2(2, 2), Vector3(x, 0, 0))
		var l := spot(Vector3(x, 1.2, 0), false)
		l.spot_range = 2.0
	for side in [1.0, -1.0]: # Both ends, so the cull's own order cannot pass it.
		camera.position.x = 8.0 * side
		await frames(8)
		var lit := []
		for i in 6:
			lit.append(brightness(Vector3(-7.5 + 3.0 * i, 0, 0)) > 0.02)
		var wanted := [false, false, false, false, true, true]
		if side < 0:
			wanted.reverse()
		expect("nearest two lamps lit, camera at x %d" % camera.position.x, lit == wanted, str(lit))
