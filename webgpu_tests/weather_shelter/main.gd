extends Node3D
# Weather kept out of rooms, the overcast sky and materials that never get wet, checked on the rendered frame (run.sh).
# Classes and properties are looked up by name, so a build without them runs the script and fails the checks.
# Arguments after "--": --out=<dir>, --only=<rooms|sky|material>

var out_dir := "user://shots"
var only := ""
var failures := 0
var env: Environment
var world_env: WorldEnvironment
var sun: DirectionalLight3D
var cam: Camera3D
var weather: Node
var preset: Resource

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			out_dir = a.substr(6)
		elif a.begins_with("--only="):
			only = a.substr(7)
	DirAccess.make_dir_recursive_absolute(out_dir)
	get_viewport().msaa_3d = Viewport.MSAA_DISABLED
	cam = Camera3D.new()
	add_child(cam)
	world_env = WorldEnvironment.new()
	add_child(world_env)
	sun = DirectionalLight3D.new()
	add_child(sun)
	if only == "" or only == "rooms":
		await _rooms()
	if only == "" or only == "material":
		await _material()
	if only == "" or only == "sky":
		await _sky()
	print("SHELTER_DONE failures=%d" % failures)
	get_tree().quit(1 if failures > 0 else 0)

func check(name_: String, ok: bool, detail: String) -> void:
	if not ok:
		failures += 1
	print("CHECK %s %s: %s" % ["ok" if ok else "fail", name_, detail])

func frames(n: int) -> void:
	for i in n:
		await get_tree().process_frame

func shot(name_: String) -> Image:
	await RenderingServer.frame_post_draw
	var img := get_viewport().get_texture().get_image()
	img.save_png(out_dir.path_join(name_ + ".png"))
	return img

# How many pixels of a differ from b by more than 3/255 in any channel, within a rectangle given in fractions of the frame.
func changed(a: Image, b: Image, rect := Rect2(0, 0, 1, 1), inverse := false) -> int:
	var w := a.get_width()
	var h := a.get_height()
	var n := 0
	for y in range(0, h, 2):
		for x in range(0, w, 2):
			var inside := rect.has_point(Vector2(float(x) / w, float(y) / h))
			if inside == inverse:
				continue
			var p := a.get_pixel(x, y)
			var q := b.get_pixel(x, y)
			if absf(p.r - q.r) > 0.012 or absf(p.g - q.g) > 0.012 or absf(p.b - q.b) > 0.012:
				n += 1
	return n

# The mean color of a rectangle of the frame.
func mean(img: Image, rect: Rect2) -> Color:
	var w := img.get_width()
	var h := img.get_height()
	var sum := Vector3()
	var n := 0
	for y in range(int(rect.position.y * h), int(rect.end.y * h), 2):
		for x in range(int(rect.position.x * w), int(rect.end.x * w), 2):
			var p := img.get_pixel(x, y)
			sum += Vector3(p.r, p.g, p.b)
			n += 1
	sum /= maxi(n, 1)
	return Color(sum.x, sum.y, sum.z)

func box(parent: Node, size: Vector3, pos: Vector3, mat: Material) -> MeshInstance3D:
	var m := MeshInstance3D.new()
	var b := BoxMesh.new()
	b.size = size
	m.mesh = b
	m.position = pos
	m.material_override = mat
	parent.add_child(m)
	return m

func paint(color: Color, roughness := 0.8) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = color
	m.roughness = roughness
	return m

func add_weather(rain: float, wet: float) -> void:
	preset = ClassDB.instantiate("WeatherPreset")
	preset.rain_intensity = rain
	preset.wetness = wet
	preset.puddles = wet * 0.8
	preset.lens_drops = 0.0
	weather = ClassDB.instantiate("Weather3D")
	weather.preset = preset
	weather.rain_quality = 2
	weather.rain_opacity = 1.0
	weather.rain_drop_width = 0.03
	weather.surface_quality = 1
	add_child(weather)

func set_weather(rain: float, wet: float) -> void:
	preset.rain_intensity = rain
	preset.wetness = wet
	preset.puddles = wet * 0.8
	weather.preset = preset

# ---------------------------------------------------------------------------------------------------------------------
# A closed room 6 x 3 x 6 m inside (walls 0.3 m), a window in the far wall, standing in the open under a flat sky color.

var room: Node3D

func build_room(windowed: bool) -> void:
	room = Node3D.new()
	add_child(room)
	var wall := paint(Color(0.55, 0.45, 0.35))
	var floor_mat := paint(Color(0.35, 0.3, 0.28), 0.7)
	box(room, Vector3(20, 0.3, 20), Vector3(0, -0.15, 0), floor_mat)
	box(room, Vector3(6.6, 0.3, 6.6), Vector3(0, 3.15, 0), wall) # roof
	box(room, Vector3(0.3, 3, 6.6), Vector3(-3.15, 1.5, 0), wall)
	box(room, Vector3(0.3, 3, 6.6), Vector3(3.15, 1.5, 0), wall)
	box(room, Vector3(6.6, 3, 0.3), Vector3(0, 1.5, 3.15), wall)
	if windowed:
		box(room, Vector3(2.0, 3, 0.3), Vector3(-2.0, 1.5, -3.15), wall)
		box(room, Vector3(2.0, 3, 0.3), Vector3(2.0, 1.5, -3.15), wall)
		box(room, Vector3(2.0, 1.0, 0.3), Vector3(0, 0.5, -3.15), wall)
		box(room, Vector3(2.0, 0.6, 0.3), Vector3(0, 2.7, -3.15), wall)
	else:
		box(room, Vector3(6.0, 3, 0.3), Vector3(0, 1.5, -3.15), wall)
	var lamp := OmniLight3D.new()
	lamp.position = Vector3(0, 2.5, 0)
	lamp.omni_range = 12.0
	lamp.light_energy = 1.5
	room.add_child(lamp)

func add_exclusion() -> Node:
	if not ClassDB.class_exists("WeatherExclusion3D"):
		print("INFO no WeatherExclusion3D in this build")
		return null
	var e: Node = ClassDB.instantiate("WeatherExclusion3D")
	e.size = Vector3(6.3, 3.6, 6.3)
	e.position = Vector3(0, 1.5, 0)
	room.add_child(e)
	return e

func _rooms() -> void:
	env = Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.2, 0.25, 0.35)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.5, 0.5, 0.55)
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	world_env.environment = env
	sun.rotation_degrees = Vector3(-55, 30, 0)
	sun.light_energy = 0.6
	sun.shadow_enabled = false

	# Inside, closed room: nothing may change when the rain starts.
	build_room(false)
	add_weather(0.0, 0.0)
	cam.position = Vector3(0.3, 1.6, 2.4)
	cam.rotation_degrees = Vector3(-12, 0, 0)
	await frames(10)
	var clear := await shot("room_closed_clear")
	set_weather(1.0, 0.0)
	await frames(10)
	var unguarded := await shot("room_closed_rain_no_box")
	var before := changed(unguarded, clear)
	add_exclusion()
	await frames(10)
	var guarded := await shot("room_closed_rain_box")
	var after := changed(guarded, clear)
	check("rain_control", before > 200, "%d pixels of rain show in a room with no box (the test can see it)" % before)
	check("rain_in_closed_room", after == 0, "%d pixels changed inside the room with the rain on" % after)

	# The same room wet: the floor keeps its dry look inside the box.
	set_weather(0.0, 1.0)
	await frames(10)
	var floor_rect := Rect2(0.3, 0.72, 0.4, 0.2)
	var wet_in := mean(await shot("room_closed_wet_box"), floor_rect)
	var dry_in := mean(clear, floor_rect)
	check("wetness_in_room", absf(wet_in.get_luminance() - dry_in.get_luminance()) < 0.004, "floor luminance dry %.4f, weather wet %.4f" % [dry_in.get_luminance(), wet_in.get_luminance()])
	room.free()
	weather.free()

	# Through a window the rain still shows, and only there.
	build_room(true)
	add_exclusion()
	add_weather(0.0, 0.0)
	cam.position = Vector3(0, 1.6, 0.8)
	cam.rotation_degrees = Vector3(0, 0, 0)
	await frames(10)
	var w_clear := await shot("room_window_clear")
	set_weather(1.0, 0.0)
	await frames(10)
	var w_rain := await shot("room_window_rain")
	# The window's opening as seen from here, a little generous.
	var opening := Rect2(0.28, 0.2, 0.44, 0.55)
	var through := changed(w_rain, w_clear, opening)
	var outside_opening := changed(w_rain, w_clear, opening, true)
	check("rain_through_window", through > 100, "%d pixels of rain in the window" % through)
	check("rain_around_window", outside_opening == 0, "%d pixels changed on the walls around the window" % outside_opening)

	# Outside, the ground still wets.
	cam.position = Vector3(0, 2.0, 9.0)
	cam.rotation_degrees = Vector3(-25, 0, 0)
	set_weather(0.0, 0.0)
	await frames(10)
	var out_dry := mean(await shot("outside_dry"), Rect2(0.02, 0.8, 0.2, 0.18))
	set_weather(0.0, 1.0)
	await frames(10)
	var out_wet := mean(await shot("outside_wet"), Rect2(0.02, 0.8, 0.2, 0.18))
	check("wetness_outside", out_dry.get_luminance() - out_wet.get_luminance() > 0.01, "ground luminance dry %.4f, wet %.4f" % [out_dry.get_luminance(), out_wet.get_luminance()])
	room.free()
	weather.free()

# ---------------------------------------------------------------------------------------------------------------------
# Two slabs side by side on the ground, one with BaseMaterial3D.disable_wetness.

func _material() -> void:
	env = Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.2, 0.25, 0.35)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.6, 0.6, 0.6)
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	world_env.environment = env
	sun.rotation_degrees = Vector3(-55, 30, 0)
	sun.light_energy = 0.8
	var holder := Node3D.new()
	add_child(holder)
	var plain := paint(Color(0.5, 0.45, 0.4))
	var guarded := paint(Color(0.5, 0.45, 0.4))
	guarded.set("disable_wetness", true)
	box(holder, Vector3(2, 0.2, 3), Vector3(-1.2, 0, 0), plain)
	box(holder, Vector3(2, 0.2, 3), Vector3(1.2, 0, 0), guarded)
	add_weather(0.0, 0.0)
	cam.position = Vector3(0, 3.5, 2.0)
	cam.rotation_degrees = Vector3(-60, 0, 0)
	await frames(20)
	var dry := await shot("material_dry")
	set_weather(0.0, 1.0)
	await frames(10)
	var wet := await shot("material_wet")
	var left := Rect2(0.25, 0.4, 0.15, 0.2)
	var right := Rect2(0.6, 0.4, 0.15, 0.2)
	var d_plain := absf(mean(dry, left).get_luminance() - mean(wet, left).get_luminance())
	var d_guard := absf(mean(dry, right).get_luminance() - mean(wet, right).get_luminance())
	check("material_control", d_plain > 0.02, "the plain material changes by %.4f when wet" % d_plain)
	check("material_disable_wetness", d_guard < 0.004, "the material with disable_wetness changes by %.4f" % d_guard)
	holder.free()
	weather.free()

# ---------------------------------------------------------------------------------------------------------------------
# The atmosphere with full cloud and no sun.

func sky_stats(img: Image) -> Array:
	var c := mean(img, Rect2(0.05, 0.02, 0.9, 0.4))
	return [c.get_luminance(), maxf(c.r, maxf(c.g, c.b)) - minf(c.r, minf(c.g, c.b))]

func _sky() -> void:
	env = Environment.new()
	env.background_mode = Environment.BG_SKY
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	env.atmosphere_enabled = true
	env.volumetric_clouds_enabled = true
	env.volumetric_clouds_coverage = 0.3
	world_env.environment = env
	sun.rotation_degrees = Vector3(-40, 30, 0)
	sun.light_energy = 1.0
	sun.shadow_enabled = false
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(4000, 4000)
	ground.mesh = pm
	ground.material_override = paint(Color(0.25, 0.3, 0.2), 1.0)
	add_child(ground)
	cam.position = Vector3(0, 2, 0)
	cam.far = 20000.0
	cam.rotation_degrees = Vector3(12, 0, 0)

	# A sweep from fair to storm: coverage, overcast and its brightness, with the sun fading out.
	var steps := [
		# coverage, overcast, brightness, sun energy
		[0.3, 0.0, 1.0, 1.0],
		[0.55, 0.25, 1.0, 0.75],
		[0.8, 0.6, 0.9, 0.45],
		[1.0, 0.85, 0.75, 0.2],
		[1.0, 1.0, 0.6, 0.0],
		[1.0, 1.0, 0.3, 0.0],
	]
	var lums: Array = []
	for i in steps.size():
		var s: Array = steps[i]
		env.volumetric_clouds_coverage = s[0]
		env.set("atmosphere_overcast", s[1])
		env.set("atmosphere_overcast_brightness", s[2])
		sun.light_energy = s[3]
		await frames(40)
		var stats := sky_stats(await shot("sky_%d" % i))
		lums.append(stats[0])
		print("INFO sky step %d coverage %.2f overcast %.2f brightness %.2f sun %.2f: luminance %.4f, spread %.4f" % [i, s[0], s[1], s[2], s[3], stats[0], stats[1]])
		if i == 4:
			check("overcast_lit_without_sun", stats[0] > 0.15, "sky luminance %.4f with full cloud and the sun at 0" % stats[0])
			check("overcast_grey", stats[1] < 0.09, "channel spread %.4f" % stats[1])
		if i == 5:
			check("storm_darker_not_black", stats[0] > 0.05 and stats[0] < lums[4] * 0.75, "sky luminance %.4f (brightness 0.3), %.4f (0.6)" % [stats[0], lums[4]])
	var ground_lum := mean(await shot("sky_ground"), Rect2(0.1, 0.8, 0.8, 0.18)).get_luminance()
	check("overcast_lights_the_ground", ground_lum > 0.01, "ground luminance %.4f in the storm step" % ground_lum)

	# Night: the overcast sky follows the sun down.
	env.set("atmosphere_overcast_brightness", 1.0)
	sun.rotation_degrees = Vector3(25, 30, 0)
	await frames(40)
	var night: Array = sky_stats(await shot("sky_night"))
	check("overcast_dark_at_night", night[0] < 0.02, "sky luminance %.4f with the sun 25 degrees below the horizon" % night[0])
