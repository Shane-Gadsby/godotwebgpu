extends Node3D

# Weather parity scene, native Vulkan and web (TASKS.md 2.88, board task 152). Arguments: native
# "-- --mode=wet --out=dir", web "?mode=wet". Modes: dry, wet, puddles (frozen at FREEZE_FRAME, then FROZEN is printed and,
# natively, a PNG is saved), video (a dry road, then rain starts and the ground wets over a few seconds; free running).
# Every line ending in #W uses the weather: run.sh strips them for the control project that must export with the scene
# shader unchanged (no weather named anywhere in the project, so the export finds no use of it).

const FREEZE_FRAME := 240
var args := {}
var mode := "dry"
var frame := 0
var cam: Camera3D
var weather: Node3D #W
var t0_ms := 0
var started := false
var rainy: Resource #W

func _parse() -> void:
	if OS.has_feature("web"):
		var raw: String = str(JavaScriptBridge.eval("location.search.substring(1)"))
		for kv in raw.split("&", false):
			var p := kv.split("=", true, 1)
			args[p[0]] = p[1] if p.size() > 1 else "1"
	else:
		for a in OS.get_cmdline_user_args():
			var p := a.trim_prefix("--").split("=", true, 1)
			args[p[0]] = p[1] if p.size() > 1 else "1"

func _noise_tex(seed_v: int, freq: float, normal: bool = false, size: int = 256) -> ImageTexture:
	var n := FastNoiseLite.new()
	n.seed = seed_v
	n.frequency = freq
	n.fractal_octaves = 4
	var img: Image = n.get_seamless_image(size, size)
	if normal:
		img.bump_map_to_normal_map(1.0)
	img.generate_mipmaps()
	return ImageTexture.create_from_image(img)

func _asphalt() -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = Color(0.62, 0.62, 0.65)
	m.albedo_texture = _noise_tex(1, 0.02)
	m.roughness = 0.92
	m.normal_enabled = true
	m.normal_texture = _noise_tex(3, 0.04, true)
	m.normal_scale = 0.25
	m.uv1_scale = Vector3(30, 30, 1)
	m.metallic_specular = 0.5
	return m

# A material with a dozen textures: the scene fragment stage must still fit them next to the weather's mask.
func _busy_material(col: Color) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = col
	m.albedo_texture = _noise_tex(11, 0.01, false, 128)
	m.metallic = 0.4
	m.metallic_texture = _noise_tex(12, 0.02, false, 128)
	m.roughness = 0.5
	m.roughness_texture = _noise_tex(13, 0.02, false, 128)
	m.normal_enabled = true
	m.normal_texture = _noise_tex(14, 0.03, true, 128)
	m.emission_enabled = true
	m.emission = Color(0.03, 0.0, 0.0)
	m.emission_texture = _noise_tex(15, 0.02, false, 128)
	m.ao_enabled = true
	m.ao_texture = _noise_tex(16, 0.02, false, 128)
	m.rim_enabled = true
	m.rim_texture = _noise_tex(17, 0.02, false, 128)
	m.clearcoat_enabled = true
	m.clearcoat_texture = _noise_tex(18, 0.02, false, 128)
	m.detail_enabled = true
	m.detail_blend_mode = BaseMaterial3D.BLEND_MODE_MUL
	m.detail_mask = _noise_tex(19, 0.02, false, 128)
	m.detail_albedo = _noise_tex(20, 0.08, false, 128)
	m.detail_normal = _noise_tex(21, 0.08, true, 128)
	m.uv2_scale = Vector3(4, 4, 1)
	return m

func _build_scene() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	var sky := Sky.new()
	var sm := ProceduralSkyMaterial.new()
	sm.sky_top_color = Color(0.35, 0.45, 0.6)
	sm.sky_horizon_color = Color(0.7, 0.75, 0.8)
	sm.ground_horizon_color = Color(0.7, 0.75, 0.8)
	sm.ground_bottom_color = Color(0.25, 0.28, 0.32)
	sky.sky_material = sm
	env.sky = sky
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.reflected_light_source = Environment.REFLECTION_SOURCE_SKY
	env.tonemap_mode = Environment.TONE_MAPPER_ACES
	env.ssr_enabled = true
	env.ssr_max_steps = 96
	env.ssr_fade_in = 0.15
	env.ssr_fade_out = 2.0
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-38, 35, 0)
	sun.light_energy = 1.2
	sun.shadow_enabled = true
	add_child(sun)

	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(300, 300)
	ground.mesh = pm
	ground.material_override = _asphalt()
	add_child(ground)

	# Lane markings: they stay painted when wet, which is what the puddle mask is read against.
	var paint := StandardMaterial3D.new()
	paint.albedo_color = Color(0.9, 0.9, 0.85)
	paint.roughness = 0.7
	for lane in [-3.0, 0.0, 3.0]:
		for k in 24:
			var d := MeshInstance3D.new()
			var dm := BoxMesh.new()
			dm.size = Vector3(0.18, 0.01, 2.0)
			d.mesh = dm
			d.position = Vector3(lane, 0.005, 12.0 - k * 4.0)
			d.material_override = paint
			add_child(d)

	# Buildings and cars to reflect in the puddles.
	var cols := [Color(0.8, 0.2, 0.15), Color(0.2, 0.35, 0.8), Color(0.85, 0.75, 0.2), Color(0.3, 0.65, 0.35), Color(0.7, 0.7, 0.72)]
	for i in 5:
		var b := MeshInstance3D.new()
		var bm := BoxMesh.new()
		bm.size = Vector3(4, 6 + i * 2, 5)
		b.mesh = bm
		b.position = Vector3(-9 if i % 2 == 0 else 9, bm.size.y * 0.5, -6 - i * 9)
		b.material_override = _busy_material(cols[i])
		add_child(b)
	for i in 3:
		var c := MeshInstance3D.new()
		var cm := BoxMesh.new()
		cm.size = Vector3(1.8, 1.2, 4.2)
		c.mesh = cm
		c.position = Vector3(-2.5 + i * 2.5, 0.6, -10 - i * 6)
		c.material_override = _busy_material(cols[(i + 2) % 5])
		add_child(c)
	var ball := MeshInstance3D.new()
	var sph := SphereMesh.new()
	ball.mesh = sph
	ball.position = Vector3(0.8, 0.5, 2.0)
	var bmat := StandardMaterial3D.new()
	bmat.albedo_color = Color(0.9, 0.9, 0.9)
	bmat.roughness = 0.15
	ball.material_override = bmat
	add_child(ball)

	cam = Camera3D.new()
	cam.position = Vector3(0, 1.5, 7)
	cam.fov = 70
	cam.far = 400
	add_child(cam)
	cam.look_at(Vector3(0, 0.6, -14))
	cam.current = true

	weather = Weather3D.new() #W
	weather.set("camera_path", NodePath("../" + String(cam.name))) #W
	weather.set("surface_quality", 2) #W
	weather.set("wetting_time", 3.0) #W
	weather.set("lens_drops_enabled", mode == "video") #W
	weather.set("rain_enabled", mode == "video") #W
	add_child(weather) #W

func _ready() -> void:
	_parse()
	mode = args.get("mode", "dry")
	rainy = load("res://rainy.tres") #W
	_build_scene()
	t0_ms = Time.get_ticks_msec()
	print("WEATHER mode=", mode, " supported=", RenderingServer.is_weather_supported(), " setting=", ProjectSettings.get_setting("rendering/webgpu/scene_feature_textures", 0), " method=", RenderingServer.get_current_rendering_method())
	if mode == "wet": #W
		weather.call("set_surface_state", 0.9, 0.0) #W
	elif mode == "puddles": #W
		weather.call("set_surface_state", 0.9, 0.9) #W
	elif mode == "video": #W
		pass #W

func _process(_delta: float) -> void:
	frame += 1
	# Natively the video is rendered at a fixed 30 fps (--write-movie), so time is the frame count; on the web it is the clock.
	var t := float(frame) / 30.0 if args.has("fixed") else float(Time.get_ticks_msec() - t0_ms) / 1000.0
	if mode == "video":
		if frame == 2:
			print("VIDEO_START")
		# Dry for a second, then the rain starts and the ground wets.
		if t > 1.0 and not started:
			started = true
			weather.call("transition_to", rainy, 1.5) #W
		cam.position.x = sin(t * 0.5) * 0.6
		cam.look_at(Vector3(0, 0.6, -14))
		return
	if frame == FREEZE_FRAME:
		print("FROZEN")
		if not OS.has_feature("web") and args.has("out"):
			var img := get_viewport().get_texture().get_image()
			var out: String = str(args["out"]) + "/native_" + mode + ".png"
			img.save_png(out)
			print("saved ", out)
			get_tree().quit()
