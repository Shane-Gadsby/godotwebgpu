extends Node3D

# Shadow clipmap parity scene, native Vulkan and web (TASKS.md 2.89, board task 157). Arguments: native
# "-- --mode=near --q=2 --out=dir", web "?mode=near&q=2". Modes: near (a road seen from head height), far (the same road
# from 80 m up, looking 1.5 km down it), video (the camera flies down the road at 60 m/s past a moving caster, free
# running; natively add --fixed so time is the frame count). near and far freeze at FREEZE_FRAME, print FROZEN and
# natively save a PNG. The sun is low, so every post throws a long shadow across the road.
# Every line ending in #C uses the clipmaps: run.sh strips them for the control project, which must export with the scene
# shader unchanged (the export scans scripts for the clipmap setting's name, so the control never spells it).

const FREEZE_FRAME := 240
const POSTS := 100
const POST_SPACING := 30.0
var args := {}
var mode := "near"
var frame := 0
var cam: Camera3D
var mover: MeshInstance3D
var t0_ms := 0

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

func _noise_tex(seed_v: int, freq: float, normal: bool = false, size: int = 128) -> ImageTexture:
	var n := FastNoiseLite.new()
	n.seed = seed_v
	n.frequency = freq
	n.fractal_octaves = 4
	var img: Image = n.get_seamless_image(size, size)
	if normal:
		img.bump_map_to_normal_map(1.0)
	img.generate_mipmaps()
	return ImageTexture.create_from_image(img)

func _ground() -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = Color(0.55, 0.52, 0.45)
	m.albedo_texture = _noise_tex(1, 0.02, false, 256)
	m.roughness = 0.95
	m.uv1_scale = Vector3(400, 400, 1)
	return m

# A material with a dozen textures: the scene fragment stage must still fit them next to the clipmap's depth array.
func _busy_material(col: Color) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = col
	m.albedo_texture = _noise_tex(11, 0.01)
	m.metallic = 0.4
	m.metallic_texture = _noise_tex(12, 0.02)
	m.roughness = 0.5
	m.roughness_texture = _noise_tex(13, 0.02)
	m.normal_enabled = true
	m.normal_texture = _noise_tex(14, 0.03, true)
	m.emission_enabled = true
	m.emission = Color(0.03, 0.0, 0.0)
	m.emission_texture = _noise_tex(15, 0.02)
	m.ao_enabled = true
	m.ao_texture = _noise_tex(16, 0.02)
	m.rim_enabled = true
	m.rim_texture = _noise_tex(17, 0.02)
	m.clearcoat_enabled = true
	m.clearcoat_texture = _noise_tex(18, 0.02)
	m.detail_enabled = true
	m.detail_blend_mode = BaseMaterial3D.BLEND_MODE_MUL
	m.detail_mask = _noise_tex(19, 0.02)
	m.detail_albedo = _noise_tex(20, 0.08)
	m.detail_normal = _noise_tex(21, 0.08, true)
	m.uv2_scale = Vector3(4, 4, 1)
	return m

func _build_scene() -> void:
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	var sky := Sky.new()
	var sm := ProceduralSkyMaterial.new()
	sm.sky_top_color = Color(0.3, 0.42, 0.62)
	sm.sky_horizon_color = Color(0.75, 0.72, 0.7)
	sm.ground_horizon_color = Color(0.75, 0.72, 0.7)
	sm.ground_bottom_color = Color(0.3, 0.28, 0.26)
	sky.sky_material = sm
	env.sky = sky
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.ambient_light_energy = 0.4
	env.reflected_light_source = Environment.REFLECTION_SOURCE_SKY
	env.tonemap_mode = Environment.TONE_MAPPER_ACES
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	# A sun 16 degrees above the horizon, to the side of the road: long shadows, to 3.5 km.
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-16, 80, 0)
	sun.light_energy = 2.4
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 3500.0
	sun.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS
	sun.light_angular_distance = float(args.get("size", "0")) # A sized sun traces the map (task 1131).
	add_child(sun)
	var vp := get_viewport()
	vp.shadow_clipmap_quality = int(args.get("q", "2")) #C
	print("SHADOWCLIPMAP supported=", vp.is_shadow_clipmap_supported(), " quality=", vp.shadow_clipmap_quality, " setting=", ProjectSettings.get_setting("rendering/webgpu/scene_feature_textures", 0), " method=", RenderingServer.get_current_rendering_method()) #C

	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(9000, 9000)
	ground.mesh = pm
	ground.material_override = _ground()
	ground.position = Vector3(0, 0, -1500)
	add_child(ground)

	var tarmac := MeshInstance3D.new()
	var tm := BoxMesh.new()
	tm.size = Vector3(10, 0.05, 3400)
	tarmac.mesh = tm
	tarmac.position = Vector3(0, 0.02, -1600)
	var tmat := StandardMaterial3D.new()
	tmat.albedo_color = Color(0.4, 0.4, 0.42)
	tmat.roughness = 0.9
	tarmac.material_override = tmat
	add_child(tarmac)

	# Posts down both sides of the road to 3 km, each 14 to 24 m tall, every fifth one a busy-material block instead.
	var cols := [Color(0.8, 0.2, 0.15), Color(0.2, 0.35, 0.8), Color(0.85, 0.75, 0.2), Color(0.3, 0.65, 0.35)]
	var busy: Array = []
	for c in cols:
		busy.append(_busy_material(c))
	var plain := StandardMaterial3D.new()
	plain.albedo_color = Color(0.85, 0.85, 0.82)
	plain.roughness = 0.7
	for i in POSTS:
		for side in [-1, 1]:
			var m := MeshInstance3D.new()
			var bm := BoxMesh.new()
			var h := 14.0 + float((i * 7 + (1 if side > 0 else 0) * 3) % 11)
			var chunky: bool = (i + (1 if side > 0 else 0)) % 5 == 0
			bm.size = Vector3(5, h, 5) if chunky else Vector3(1.6, h, 1.6)
			m.mesh = bm
			m.position = Vector3(side * 11.0, h * 0.5, -20.0 - i * POST_SPACING)
			m.material_override = busy[i % 4] if chunky else plain
			add_child(m)

	# A caster that moves every frame, near the camera: it lands in the near levels' dynamic layers.
	mover = MeshInstance3D.new()
	var mm := BoxMesh.new()
	mm.size = Vector3(2.0, 4.0, 2.0)
	mover.mesh = mm
	mover.material_override = busy[0]
	add_child(mover)

	cam = Camera3D.new()
	cam.fov = 60
	cam.far = 4000
	add_child(cam)
	cam.current = true
	_place_camera(0.0)

func _place_camera(t: float) -> void:
	if mode == "far":
		cam.position = Vector3(0, 80, 30)
		cam.look_at(Vector3(0, 0, -1500))
		cam.fov = 40
	elif mode == "video":
		var z := 10.0 - 60.0 * t
		cam.position = Vector3(sin(t * 0.7) * 3.0, 3.0 + sin(t * 1.3) * 0.4, z)
		cam.look_at(Vector3(0, 6.0, z - 120.0))
	else:
		cam.position = Vector3(0, 2.0, 12)
		cam.look_at(Vector3(0, 8.0, -220))
	var mz := cam.position.z - 40.0 - 20.0 * sin(t)
	mover.position = Vector3(-6.0 + 4.0 * sin(t * 2.0), 2.0, mz if mode == "video" else -30.0 - 10.0 * sin(t))

func _ready() -> void:
	_parse()
	mode = args.get("mode", "near")
	_build_scene()
	t0_ms = Time.get_ticks_msec()
	print("SHADOWCLIPMAP_SCENE setting=", ProjectSettings.get_setting("rendering/webgpu/scene_feature_textures", 0), " method=", RenderingServer.get_current_rendering_method())

func _process(_delta: float) -> void:
	frame += 1
	# Natively the video is rendered at a fixed 30 fps (--write-movie), so time is the frame count; on the web it is the clock.
	var t := float(frame) / 30.0 if args.has("fixed") else float(Time.get_ticks_msec() - t0_ms) / 1000.0
	if mode == "video":
		if frame == 2:
			print("VIDEO_START")
		_place_camera(t)
		return
	# Still modes: the camera is fixed and the moving caster stops at FREEZE_FRAME, so the pictures taken a moment later agree.
	_place_camera(float(mini(frame, FREEZE_FRAME)) / 60.0)
	if frame == FREEZE_FRAME:
		var info: Dictionary = RenderingServer.viewport_get_shadow_clipmap_info(get_viewport().get_viewport_rid()) #C
		print("CLIPMAP_INFO ", info.get("memory_bytes", -1), " bytes, ", info.get("layers", -1), " layers, ", info.get("levels", -1), " levels") #C
		print("FROZEN")
		if not OS.has_feature("web") and args.has("out"):
			var img := get_viewport().get_texture().get_image()
			var out: String = str(args["out"]) + "/native_" + mode + "_q" + str(args.get("q", "2")) + ".png"
			img.save_png(out)
			print("saved ", out)
			get_tree().quit()
