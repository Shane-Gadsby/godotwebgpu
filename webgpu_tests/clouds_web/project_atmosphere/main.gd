extends Node3D
# The control for clouds_web/project: the same scene and page API with the atmosphere on and NO volumetric clouds (nothing in
# this file names them), so the web export must create no cloud pass and declare no cloud shadow texture. Generated from
# ../project/main.gd by dropping the lines that switch the clouds on; keep the two in step.
# The volumetric clouds on WebGPU (webgpu_notes/TASKS.md section 2.80, "On the web") against native Vulkan: still shots of
# a cumulus sky at noon, an overcast, a sunset and the cloud shadows on the ground, and a frame-exact flight under a
# moving sun (the video).
#
# Native: godot --path <this> --rendering-driver vulkan -- --out=<dir> [--shots=a,b] [--quality=0..4] [--video=N]
#   saves <dir>/<shot>.png for each shot; --video=N saves video_0000.png ... (N frames, one per engine frame).
# Web: the page calls window.cloudShot("cumulus_noon"), window.cloudQuality(q), window.cloudVideoStart() (the video's
#   state follows the engine's frame count from then on) and window.cloudBench(q, on), and reads window.cloudDraws, the
#   number of frames the engine has drawn, to know a change reached the screen.
#
# Both sides set the same state per shot, so a difference between two captures is the renderer's. Nothing here depends on
# the clock: the wind is off and the project's time_rollover_secs is tiny (the noise's slow evolution reads the renderer's
# time, and a native and a web run never agree on that).

const SHOTS := {
	# name: [sun elevation, sun azimuth, camera height (m), camera pitch, camera azimuth, fov, coverage, type, density]
	"cumulus_noon": [58.0, 20.0, 120.0, 12.0, 0.0, 75.0, 0.45, 0.65, 1.0],
	"overcast": [45.0, 20.0, 120.0, 10.0, 0.0, 75.0, 1.0, 0.3, 1.0],
	"sunset": [2.5, 0.0, 120.0, 6.0, 10.0, 75.0, 0.5, 0.6, 1.0],
	# The cloud shadows on the ground: from 600 m, looking down at the dappled fields and the pillars.
	"shadows": [40.0, 30.0, 600.0, -30.0, 0.0, 80.0, 0.5, 0.65, 1.0],
}
const VIDEO_FRAMES := 240 # 8 s at 30 frames a second.
const VIDEO_SPEED := 8.0 # Metres a frame: 240 m/s at 30 fps, the speed the clouds' history has to hold up at.

var out_dir := ""
var env: Environment
var sun: DirectionalLight3D
var cam: Camera3D
var scenery: Node3D
var draws := 0
var video_frame := -1 # >= 0 while the web page has the video running.
var bench_move := false
var _js_callbacks := []

func _ready() -> void:
	env = Environment.new()
	env.background_mode = Environment.BG_SKY # No Sky resource: the atmosphere draws it.
	env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	env.atmosphere_enabled = true
	pass
	env.volumetric_clouds_wind_speed = 0.0
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	sun = DirectionalLight3D.new()
	sun.light_angular_distance = 0.0 # The real sun's size from the atmosphere.
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 600.0
	add_child(sun)
	cam = Camera3D.new()
	cam.far = 200000.0
	add_child(cam)
	_build_scenery()
	scenery.visible = true
	_apply("cumulus_noon")

	if OS.has_feature("web"):
		var window := JavaScriptBridge.get_interface("window")
		var cb_shot := JavaScriptBridge.create_callback(func(a): _apply(String(a[0])))
		var cb_quality := JavaScriptBridge.create_callback(func(a): null)
		var cb_video := JavaScriptBridge.create_callback(func(_a): video_frame = 0)
		var cb_bench := JavaScriptBridge.create_callback(func(a): _bench(int(a[0]), bool(a[1])))
		_js_callbacks = [cb_shot, cb_quality, cb_video, cb_bench]
		window.cloudShot = cb_shot
		window.cloudQuality = cb_quality
		window.cloudVideoStart = cb_video
		window.cloudBench = cb_bench
		# What the page can read back: the setting the export injected, and whether the clouds exist in this engine.
		window.cloudSetting = int(ProjectSettings.get_setting("rendering/webgpu/scene_feature_textures", -1))
		window.cloudSupported = RenderingServer.is_volumetric_clouds_supported()
		window.cloudReady = true
		# A page query picks a frame-cost arm for gpu_time.mjs: ?bench=off|1|2|3|4 (quality; off is the clouds off with the
		# atmosphere on), &move=1 (the camera and the sun move every frame, the worst case), &shot=<name>.
		var query := String(JavaScriptBridge.eval("location.search"))
		var bench_arm := ""
		for kv in query.trim_prefix("?").split("&"):
			var parts := kv.split("=")
			if parts.size() == 2 and parts[0] == "bench":
				bench_arm = parts[1]
			elif parts.size() == 2 and parts[0] == "move":
				bench_move = parts[1] == "1"
			elif parts.size() == 2 and parts[0] == "shot" and SHOTS.has(parts[1]):
				_apply(parts[1])
		if not bench_arm.is_empty():
			_bench(int(bench_arm) if bench_arm != "off" else 2, bench_arm != "off")
		return

	var shots: PackedStringArray = PackedStringArray(SHOTS.keys())
	var video_frames := 0
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			out_dir = a.substr(6)
		elif a.begins_with("--shots="):
			shots = a.substr(8).split(",")
		elif a.begins_with("--quality="):
			pass
		elif a.begins_with("--video="):
			video_frames = int(a.substr(8))
	if out_dir.is_empty():
		return
	DirAccess.make_dir_recursive_absolute(out_dir)
	if video_frames > 0:
		for f in video_frames:
			_video_state(f)
			await RenderingServer.frame_post_draw
			get_viewport().get_texture().get_image().save_png("%s/video_%04d.png" % [out_dir, f])
		print("CLOUDS_DONE")
		get_tree().quit()
		return
	for s in shots:
		_apply(s)
		await _settle()
		get_viewport().get_texture().get_image().save_png("%s/%s.png" % [out_dir, s])
		print("SHOT ", s)
	print("CLOUDS_DONE")
	get_tree().quit()

func _process(_delta: float) -> void:
	draws += 1
	if bench_move:
		_video_state(draws % VIDEO_FRAMES)
	if video_frame >= 0:
		_video_state(video_frame)
		video_frame += 1
	if OS.has_feature("web"):
		JavaScriptBridge.get_interface("window").cloudDraws = draws

func _settle() -> void:
	# The atmosphere's LUTs, the radiance map the sky draws for ambient light, and the clouds' history (a few frames to
	# converge on a still view) take a while to settle; a shot waits for all of them.
	for i in 40:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw

func _dir(elevation: float, azimuth: float) -> Vector3:
	var el := deg_to_rad(elevation)
	var az := deg_to_rad(azimuth)
	return Vector3(sin(az) * cos(el), sin(el), -cos(az) * cos(el))

func _aim_light(l: Light3D, elevation: float, azimuth: float) -> void:
	# +Z of the light's basis points toward the light.
	var d := _dir(elevation, azimuth)
	l.basis = Basis.looking_at(-d, Vector3.UP if absf(d.y) < 0.99 else Vector3.RIGHT)

func _look(position: Vector3, pitch: float, azimuth: float, fov: float) -> void:
	cam.position = position
	cam.fov = fov
	var d := _dir(pitch, azimuth)
	cam.look_at(cam.position + d, Vector3.UP if absf(d.y) < 0.99 else Vector3.RIGHT)

func _clouds(coverage: float, type: float, density: float) -> void:
	env.volumetric_clouds_coverage = coverage
	env.volumetric_clouds_type = type
	env.volumetric_clouds_density = density

func _apply(shot: String) -> void:
	var p: Array = SHOTS[shot]
	_aim_light(sun, p[0], p[1])
	_look(Vector3(0, p[2], 0), p[3], p[4], p[5])
	_clouds(p[6], p[7], p[8])

# The video: the sun sinks from 36 to 5 degrees while the camera flies along -Z at 240 m/s, 150 m up, looking at the
# clouds and the ground under them. Every state is a function of the frame, so native and web render the same frames.
func _video_state(f: int) -> void:
	var t := float(f) / float(VIDEO_FRAMES - 1)
	_aim_light(sun, lerpf(36.0, 5.0, t), 20.0)
	_look(Vector3(0, 150.0, -float(f) * VIDEO_SPEED), 8.0, 0.0, 75.0)
	_clouds(0.5, 0.6, 1.0)

# Frame cost: the clouds on at the given quality (1 low .. 4 ultra), or off with the atmosphere still on.
func _bench(quality: int, on: bool) -> void:
	_apply("cumulus_noon")
	pass
	pass

# A material with many textures, as a real asset has: if the scene shader had no room for them (the web's budget, with the
# aerial perspective's two bindings), this is where it would show.
func _texture_img(seed_value: int, grey: bool, size := 64) -> ImageTexture:
	var rng := RandomNumberGenerator.new()
	rng.seed = seed_value
	var img := Image.create(size, size, true, Image.FORMAT_RGBA8)
	var cells := 8
	for y in size:
		for x in size:
			var c := ((x * cells / size) + (y * cells / size)) % 2
			var n := rng.randf() * 0.12
			var v := 0.35 + 0.3 * c + n
			img.set_pixel(x, y, Color(v, v, v) if grey else Color(v, 0.5 + 0.3 * c - n, 0.4 + n))
	img.generate_mipmaps()
	return ImageTexture.create_from_image(img)

func _heavy_material(tint: Color) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = tint
	m.albedo_texture = _texture_img(1, false)
	m.normal_enabled = true
	m.normal_texture = _texture_img(2, false)
	m.roughness_texture = _texture_img(3, true)
	m.metallic_texture = _texture_img(4, true)
	m.metallic = 0.3
	m.ao_enabled = true
	m.ao_texture = _texture_img(5, true)
	m.emission_enabled = true
	m.emission_texture = _texture_img(6, true)
	m.emission_energy_multiplier = 0.15
	m.rim_enabled = true
	m.rim_texture = _texture_img(7, true)
	m.clearcoat_enabled = true
	m.clearcoat_texture = _texture_img(8, true)
	m.detail_enabled = true
	m.detail_mask = _texture_img(9, true)
	m.detail_albedo = _texture_img(10, false)
	m.detail_normal = _texture_img(11, false)
	m.uv1_scale = Vector3(40, 40, 1)
	return m

func _build_scenery() -> void:
	scenery = Node3D.new()
	scenery.visible = false
	add_child(scenery)
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	# The ground: one big plane, in a plain material (the haze reads on a flat colour).
	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(120000, 120000)
	ground.mesh = plane
	var gm := StandardMaterial3D.new()
	gm.albedo_color = Color(0.32, 0.4, 0.22)
	gm.roughness = 1.0
	ground.material_override = gm
	scenery.add_child(ground)
	# Pillars in two rows from 150 m out, in the many-textures material, so a haze ramp reads along them.
	var heavy := _heavy_material(Color(0.85, 0.8, 0.7))
	for i in 14:
		var d := 150.0 * pow(1.38, i)
		for side in [-1.0, 1.0]:
			var mi := MeshInstance3D.new()
			var box := BoxMesh.new()
			var h := 40.0 + d * 0.05
			box.size = Vector3(20.0 + d * 0.02, h, 20.0 + d * 0.02)
			mi.mesh = box
			mi.material_override = heavy
			mi.position = Vector3(side * (60.0 + d * 0.35) , h * 0.5, -d)
			scenery.add_child(mi)
	# Hills and mountains, in plain materials of three hues, from 3 to 45 km.
	var hues := [Color(0.3, 0.33, 0.2), Color(0.42, 0.36, 0.3), Color(0.5, 0.5, 0.55)]
	for i in 30:
		var d := rng.randf_range(3000.0, 45000.0)
		var cone := CylinderMesh.new()
		var h := rng.randf_range(0.08, 0.2) * d
		cone.top_radius = 0.0
		cone.bottom_radius = h * rng.randf_range(1.2, 2.2)
		cone.height = h
		cone.radial_segments = 12
		var mi := MeshInstance3D.new()
		mi.mesh = cone
		var mm := StandardMaterial3D.new()
		mm.albedo_color = hues[i % 3]
		mm.roughness = 1.0
		mi.material_override = mm
		mi.position = Vector3(rng.randf_range(-0.9, 0.9) * d * 0.9, h * 0.5, -d)
		scenery.add_child(mi)
