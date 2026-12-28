# Lights, probes and decals moving onto objects must not build programs where they cannot compile in the background (in a
# browser; natively the counts must be those from before, task 847): 200 objects, 8 omni lights, a spot
# and an area light, two reflection probes and decals. Phases:
#   none   all of them hidden;
#   away   all in view, touching no object: the picture must equal "none" (the loops with nothing in them);
#   on     lights and decals moved onto objects, objects moved into the probe: no program may be built;
#   sweep  the lights orbit: no program may be built;
#   back   as "away": no program may be built, and the picture must equal "none" (no counts left over from another object).
#   order  two rows of one mesh, one of them lit, added in turn: each row must stay one draw per pass, so the sort keeps
#          the objects lit alike together although it no longer puts what is lit before the mesh.
# "-- --out=<dir>" saves the pictures.
# With "--bench" (web: ?bench) the lights wait away from the objects for 4 s, then orbit among them for ever, for timing.
# ?bench&fill stays still instead, with a floor under it all that fills the screen and that nothing touches: what an
# object pays per pixel for the view's lights. The page's window.benchSums has the renderer's measured times, summed.
extends Node3D

const COLUMNS := 20
const ROWS := 10
const OMNIS := 8
const BENCH_WAIT := 4.0

var lights: Array[Light3D] = []
var decals: Array[Decal] = []
var probes: Array[ReflectionProbe] = []
var movers: Array[MeshInstance3D] = []
var mover_homes: Array[Vector3] = []
var out_dir := ""
var bench := false
var moving := false
var fill := false
var sums := { "frames": 0, "cpu": 0.0, "gpu": 0.0 }
var time := 0.0


func _material(kind: int) -> Material:
	var m := StandardMaterial3D.new()
	m.albedo_color = [Color(0.8, 0.8, 0.8), Color(0.7, 0.5, 0.4), Color(0.4, 0.6, 0.8), Color(0.6, 0.7, 0.5)][kind]
	m.roughness = [0.3, 0.6, 0.8, 0.5][kind]
	if kind == 2:
		m.shading_mode = BaseMaterial3D.SHADING_MODE_PER_VERTEX
	if kind == 3:
		m.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	return m


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			out_dir = a.substr(6)
		elif a == "--bench":
			bench = true
	if OS.has_feature("web"):
		var query := str(JavaScriptBridge.eval("location.search"))
		bench = query.contains("bench")
		fill = query.contains("fill")

	var camera := Camera3D.new()
	camera.position = Vector3(0, 22, 0)
	camera.rotation_degrees = Vector3(-90, 0, 0)
	camera.fov = 40
	add_child(camera)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.1, 0.1, 0.12)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.3, 0.3, 0.35)
	var world := WorldEnvironment.new()
	world.environment = env
	add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.light_energy = 0.3
	add_child(sun)

	var mesh := SphereMesh.new()
	mesh.radius = 0.4
	mesh.height = 0.8
	mesh.radial_segments = 24
	mesh.rings = 12
	var materials: Array[Material] = []
	for k in 4:
		materials.push_back(_material(k))
	for z in ROWS:
		for x in COLUMNS:
			var mi := MeshInstance3D.new()
			mi.mesh = mesh
			mi.material_override = materials[(x + z) % 4]
			mi.position = Vector3((x - (COLUMNS - 1) * 0.5) * 1.2, 0, (z - (ROWS - 1) * 0.5) * 1.2)
			add_child(mi)
			if x == COLUMNS - 1 and z >= 2 and z < 6:
				movers.push_back(mi)
				mover_homes.push_back(mi.position)

	for i in OMNIS:
		var omni := OmniLight3D.new()
		omni.omni_range = 2.0
		omni.light_energy = 2.0
		omni.light_color = Color.from_hsv(i / float(OMNIS), 0.7, 1.0)
		add_child(omni)
		lights.push_back(omni)
	var spot := SpotLight3D.new()
	spot.spot_range = 2.5
	spot.spot_angle = 40
	spot.light_energy = 3.0
	spot.rotation_degrees = Vector3(-90, 0, 0)
	add_child(spot)
	lights.push_back(spot)

	var area := AreaLight3D.new()
	area.area_size = Vector2(1.0, 0.6)
	area.area_range = 2.5
	area.light_energy = 3.0
	area.rotation_degrees = Vector3(-90, 0, 0)
	add_child(area)
	lights.push_back(area)

	# Two probes that overlap in part, off the grid: moved objects end up in one, two or none.
	for setup in [[Vector3(13.2, 0, -0.6), Vector3(2.4, 2.4, 6.0), Color(1, 0.1, 0.1)], [Vector3(13.2, 0, 1.2), Vector3(2.6, 2.6, 3.0), Color(0.1, 0.1, 1)]]:
		var probe := ReflectionProbe.new()
		probe.position = setup[0]
		probe.size = setup[1]
		probe.ambient_mode = ReflectionProbe.AMBIENT_COLOR
		probe.ambient_color = setup[2]
		probe.ambient_color_energy = 2.0
		add_child(probe)
		probes.push_back(probe)

	var image := Image.create(8, 8, false, Image.FORMAT_RGBA8)
	image.fill(Color(0.1, 0.9, 0.2))
	var texture := ImageTexture.create_from_image(image)
	for i in 3:
		var decal := Decal.new()
		decal.size = Vector3(1.6, 2.0, 1.6)
		decal.texture_albedo = texture
		add_child(decal)
		decals.push_back(decal)

	if fill:
		var floor_mesh := PlaneMesh.new()
		floor_mesh.size = Vector2(60, 40)
		var floor_instance := MeshInstance3D.new()
		floor_instance.mesh = floor_mesh
		floor_instance.material_override = _material(0)
		floor_instance.position.y = -4.0
		add_child(floor_instance)
	if bench:
		RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
		_place(false)
	else:
		_run()


func _place(on: bool) -> void:
	for i in lights.size():
		var p := Vector3((i % 4 - 1.5) * 4.0, 1.2 if on else 6.0, (i / 4 - 1.0) * 2.5)
		if i == OMNIS:
			p = Vector3(1.8, 1.6 if on else 7.0, 3.0)
		elif i == OMNIS + 1:
			p = Vector3(-3.0, 1.4 if on else 7.0, -3.0)
		lights[i].position = p
	for i in decals.size():
		decals[i].position = Vector3((i - 1) * 5.0 + 0.6, 0.3 if on else 8.0, 0.6)


func _show(visible_: bool) -> void:
	for l in lights:
		l.visible = visible_
	for d in decals:
		d.visible = visible_
	for probe in probes:
		probe.visible = visible_


func _move_objects(into_probe: bool) -> void:
	for i in movers.size():
		movers[i].position = mover_homes[i] + Vector3(13.2 - mover_homes[i].x if into_probe else 0.0, 0, 0)


func _compiled() -> int:
	var total := 0
	for monitor in [Performance.PIPELINE_COMPILATIONS_CANVAS, Performance.PIPELINE_COMPILATIONS_MESH, Performance.PIPELINE_COMPILATIONS_SURFACE, Performance.PIPELINE_COMPILATIONS_DRAW, Performance.PIPELINE_COMPILATIONS_SPECIALIZATION]:
		total += int(Performance.get_monitor(monitor))
	return total


func _frames(n: int) -> void:
	for i in n:
		await get_tree().process_frame


func _picture(label: String) -> Image:
	await RenderingServer.frame_post_draw
	var image := get_viewport().get_texture().get_image()
	if out_dir != "":
		image.save_png(out_dir.path_join(label + ".png"))
	return image


# Pixels that differ by more than 1/255 in a channel.
func _differing(a: Image, b: Image) -> int:
	var count := 0
	for y in a.get_height():
		for x in a.get_width():
			var p := a.get_pixel(x, y)
			var q := b.get_pixel(x, y)
			if absf(p.r - q.r) > 0.006 or absf(p.g - q.g) > 0.006 or absf(p.b - q.b) > 0.006:
				count += 1
	return count


var failures := 0

# Natively (and in a browser that compiles in the background) each object takes its own program, as before task 847, so
# the programs built and the draw calls must be those of webgpu-4.8 at b3c2f82ea60. On the web this project waits for
# shaders, where the view's lights pick the program.
var per_view := OS.has_feature("web")
const NATIVE_BUILT := { "before": 12, "on": 23, "sweep": 20, "back": 0, "all": 55 }
const NATIVE_DRAWS := { "none": 4, "away": 4, "on": 100, "back": 4, "order": 2 }
var drawn := {}


func _check(ok: bool, what: String) -> void:
	print("%s %s" % ["ok  " if ok else "FAIL", what])
	failures += 0 if ok else 1


func _draws() -> int:
	await _frames(5)
	await RenderingServer.frame_post_draw
	return get_viewport().get_render_info(Viewport.RENDER_INFO_TYPE_VISIBLE, Viewport.RENDER_INFO_DRAW_CALLS_IN_FRAME)


func _built(phase: String, count: int, what: String) -> void:
	var expected: int = 0 if per_view else NATIVE_BUILT[phase]
	_check(count == expected, "%s built %d programs (%d)" % [what, count, expected])


func _check_order() -> void:
	_show(false)
	for child in get_children():
		if child is MeshInstance3D:
			child.visible = false
	var empty := await _draws()
	var mesh := SphereMesh.new()
	mesh.radius = 0.2
	mesh.height = 0.4
	var material := _material(0)
	for i in 80:
		var mi := MeshInstance3D.new()
		mi.mesh = mesh
		mi.material_override = material
		mi.position = Vector3((i / 2 - 20) * 0.15, 0, -4.0 if i % 2 else 4.0)
		add_child(mi)
	var lamp := OmniLight3D.new()
	lamp.position = Vector3(0, 1, -4)
	lamp.omni_range = 4.5
	add_child(lamp)
	var rows := await _draws() - empty
	drawn.order = rows
	_check(rows > 0 and rows <= 4, "two rows of one mesh, one lit, draw in %d calls (at most 2 per pass, 4)" % rows)


func _run() -> void:
	_place(false)
	_show(false)
	await _frames(20)
	drawn.none = await _draws()
	var none := await _picture("none")
	_show(true)
	await _frames(40)
	drawn.away = await _draws()
	var away := await _picture("away")
	var warm := _compiled()
	print("programs built before anything touched an object: %d" % warm)

	_place(true)
	_move_objects(true)
	await _frames(20)
	drawn.on = await _draws()
	var on := await _picture("on")
	var after_on := _compiled()
	_built("on", after_on - warm, "moving onto objects")

	for step in 120:
		for i in OMNIS:
			var angle := step * 0.05 + i * TAU / OMNIS
			lights[i].position = Vector3(cos(angle) * (3.0 + i), 1.2, sin(angle * 1.3) * 5.0)
		await get_tree().process_frame
	var after_sweep := _compiled()
	_built("sweep", after_sweep - after_on, "the sweep")

	_place(false)
	_move_objects(false)
	await _frames(20)
	drawn.back = await _draws()
	var back := await _picture("back")
	_built("back", _compiled() - after_sweep, "moving off again")

	var changed := _differing(away, on)
	_check(changed > 2000, "the lights, decals and probe show when on the objects: %d pixels (>2000)" % changed)
	var untouched := _differing(none, away)
	_check(untouched == 0, "in view but touching nothing: %d pixels differ from none (0)" % untouched)
	var left_over := _differing(none, back)
	_check(left_over == 0, "after moving off: %d pixels differ from none (0)" % left_over)
	await _check_order()
	print("programs built in all: %d, before anything touched an object: %d; draw calls: %s" % [_compiled(), warm, drawn])
	if not per_view:
		_check(warm == NATIVE_BUILT.before, "before anything touched an object: %d programs (%d)" % [warm, NATIVE_BUILT.before])
		_check(_compiled() == NATIVE_BUILT.all, "programs built in all: %d (%d)" % [_compiled(), NATIVE_BUILT.all])
		for phase in NATIVE_DRAWS:
			_check(drawn[phase] == NATIVE_DRAWS[phase], "%s: %d draw calls (%d)" % [phase, drawn[phase], NATIVE_DRAWS[phase]])
	print("RESULT: %d failed" % failures)
	get_tree().quit(1 if failures else 0)


func _process(delta: float) -> void:
	if not bench:
		return
	var viewport := get_viewport().get_viewport_rid()
	sums.frames += 1
	sums.cpu += RenderingServer.viewport_get_measured_render_time_cpu(viewport) + RenderingServer.get_frame_setup_time_cpu()
	sums.gpu += RenderingServer.viewport_get_measured_render_time_gpu(viewport)
	if OS.has_feature("web"):
		JavaScriptBridge.eval("window.benchSums=%s" % JSON.stringify(sums))
	time += delta
	if fill or time < BENCH_WAIT:
		return
	if not moving:
		moving = true
		_place(true)
		print("MOVING")
	for i in OMNIS:
		var angle := time * 0.7 + i * TAU / OMNIS
		lights[i].position = Vector3(cos(angle) * (3.0 + i), 1.2, sin(angle * 1.3) * 5.0)
