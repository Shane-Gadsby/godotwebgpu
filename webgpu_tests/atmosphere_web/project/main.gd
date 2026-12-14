extends Node3D
# The atmosphere on WebGPU (webgpu_notes/TASKS.md section 2.77) against native Vulkan: the sky alone at several times of
# day (phase A), the same with distant scenery whose haze is the aerial perspective (phase B, the geo_* shots), and a sweep
# of the sun (sky only, or with the scenery: --sweep-geo / window.atmoSweepGeo).
#
# Native: godot --path <this> --rendering-driver vulkan -- --out=<dir> [--shots=a,b] [--sweep=N]
#   saves <dir>/<shot>.png for each shot, and with --sweep=N the frames sweep_0000.png ... (N frames); --sweep-geo
#   puts the scenery in the sweep, --only-sky / --only-geo keep one group of shots.
# Web: the page calls window.atmoShot("noon"), window.atmoSweep(0.25) and window.atmoBench(quality, on), and reads
#   window.atmoDraws, the number of frames the engine has drawn, to know a change reached the screen.
#
# Both sides set the same state per shot, so a difference between two captures is the renderer's.

const SHOTS := {
	# name: [sun elevation, sun azimuth, camera elevation, camera azimuth, fov, moon and stars on]
	"noon": [62.0, 0.0, 28.0, 0.0, 75.0, false],
	"golden_hour": [7.0, 0.0, 10.0, 0.0, 75.0, false],
	"sunset": [0.4, 0.0, 6.0, 0.0, 75.0, false],
	"dusk": [-5.0, 0.0, 12.0, 0.0, 75.0, false],
	"night": [-40.0, 180.0, 32.0, 20.0, 14.0, true],
	"stars": [-40.0, 180.0, 62.0, 0.0, 90.0, true],
	# With the scenery (a 7th element): looking along -Z at pillars, hills and mountains from 150 m to 40 km.
	"geo_noon": [48.0, 25.0, 2.0, 0.0, 70.0, false, true],
	"geo_golden_hour": [6.0, 20.0, 2.0, 0.0, 70.0, false, true],
	"geo_sunset": [0.6, 15.0, 2.0, 0.0, 70.0, false, true],
	"geo_night": [-30.0, 160.0, 4.0, 0.0, 70.0, true, true],
	# An 8th element: the sun casts shadows and the aerial haze carries light shafts (Environment.atmosphere_shafts), the
	# beams between the two rows of pillars.
	"geo_shafts": [3.0, 7.0, 2.0, 0.0, 70.0, false, true, true],
}
# The sweep: the sun from 24 degrees above the horizon to 12 below it, looking at it.
const SWEEP_FROM := 24.0
const SWEEP_TO := -12.0

var out_dir := ""
var env: Environment
var sun: DirectionalLight3D
var moon: DirectionalLight3D
var cam: Camera3D
var scenery: Node3D
var draws := 0
var scenery_sweep := false
var bench_geo := false
var bench_aerial := 1.0
var anim := false # ?anim=1: the sun keeps moving, so the sky-view LUT is redone every frame (the worst case of the cost).
var _js_callbacks := []

func _ready() -> void:
	env = Environment.new()
	env.background_mode = Environment.BG_SKY # No Sky resource: the atmosphere draws it.
	env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	env.atmosphere_enabled = true
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	sun = DirectionalLight3D.new()
	sun.light_angular_distance = 0.0 # The real sun's size from the atmosphere.
	add_child(sun)
	moon = DirectionalLight3D.new()
	moon.light_color = Color(0.8, 0.88, 1.0)
	moon.light_angular_distance = 2.0 # Bigger than the real moon, so it reads in a capture.
	moon.visible = false
	add_child(moon)
	cam = Camera3D.new()
	cam.far = 200000.0
	add_child(cam)
	_build_scenery()
	_apply("noon")

	if OS.has_feature("web"):
		var window := JavaScriptBridge.get_interface("window")
		var cb_shot := JavaScriptBridge.create_callback(func(a): _apply(String(a[0])))
		var cb_sweep := JavaScriptBridge.create_callback(func(a): _sweep(float(a[0])))
		var cb_bench := JavaScriptBridge.create_callback(func(a): _bench(int(a[0]), bool(a[1])))
		var cb_sweep_geo := JavaScriptBridge.create_callback(func(a): _sweep(float(a[0]), true))
		_js_callbacks = [cb_shot, cb_sweep, cb_bench, cb_sweep_geo]
		window.atmoShot = cb_shot
		window.atmoSweep = cb_sweep
		window.atmoSweepGeo = cb_sweep_geo
		# A control for the pixel numbers: the haze's strength (1 is the default, 0 is none).
		var cb_aerial := JavaScriptBridge.create_callback(func(a): env.atmosphere_aerial_perspective = float(a[0]))
		_js_callbacks.append(cb_aerial)
		window.atmoAerial = cb_aerial
		# What the page can read back: the setting the export injected, and whether the engine drew a frame.
		window.atmoSetting = int(ProjectSettings.get_setting("rendering/webgpu/scene_feature_textures", -1))
		window.atmoBench = cb_bench
		window.atmoReady = true
		# A page query picks a frame-cost arm for perf_guard/gpu_time.mjs: ?bench=off|0|1|2|3 (quality), &anim=1, &geo=1 (scenery),
		# &aerial=0 (no aerial passes), or ?shot=<name>.
		var query := String(JavaScriptBridge.eval("location.search"))
		var bench_arm := ""
		for kv in query.trim_prefix("?").split("&"):
			var parts := kv.split("=")
			if parts.size() == 2 and parts[0] == "bench":
				bench_arm = parts[1]
			elif parts.size() == 2 and parts[0] == "anim":
				anim = parts[1] == "1"
			elif parts.size() == 2 and parts[0] == "shot" and SHOTS.has(parts[1]):
				_apply(parts[1]) # Start on one of the shots (without a bench arm), to cost or inspect it.
			elif parts.size() == 2 and parts[0] == "geo":
				bench_geo = parts[1] == "1" # The scenery in the frame, so the aerial perspective has something to haze.
			elif parts.size() == 2 and parts[0] == "aerial":
				bench_aerial = float(parts[1]) # 0: the aerial passes are skipped, to cost them against the rest.
		if not bench_arm.is_empty():
			_bench(int(bench_arm) if bench_arm != "off" else 1, bench_arm != "off")
		return

	var shots: PackedStringArray = PackedStringArray(SHOTS.keys())
	var sweep_frames := 0
	for a in OS.get_cmdline_user_args():
		if a == "--sweep-geo":
			scenery_sweep = true
		elif a.begins_with("--aerial="):
			env.atmosphere_aerial_perspective = float(a.substr(9))
		elif a == "--only-sky":
			shots = PackedStringArray(SHOTS.keys().filter(func(k): return SHOTS[k].size() < 7))
		elif a == "--only-geo":
			shots = PackedStringArray(SHOTS.keys().filter(func(k): return SHOTS[k].size() >= 7))
		elif a.begins_with("--out="):
			out_dir = a.substr(6)
		elif a.begins_with("--shots="):
			shots = a.substr(8).split(",")
		elif a.begins_with("--sweep="):
			sweep_frames = int(a.substr(8))
	if out_dir.is_empty():
		return
	DirAccess.make_dir_recursive_absolute(out_dir)
	for s in shots:
		_apply(s)
		await _settle()
		get_viewport().get_texture().get_image().save_png("%s/%s.png" % [out_dir, s])
		print("SHOT ", s)
	for f in sweep_frames:
		_sweep(float(f) / float(maxi(sweep_frames - 1, 1)), scenery_sweep)
		await _settle()
		get_viewport().get_texture().get_image().save_png("%s/sweep_%04d.png" % [out_dir, f])
	print("ATMOWEB_DONE")
	get_tree().quit()

func _process(_delta: float) -> void:
	draws += 1
	if anim:
		_aim_light(sun, lerpf(SWEEP_FROM, SWEEP_TO, 0.5 + 0.5 * sin(float(Time.get_ticks_msec()) * 0.0015)), 0.0)
	if OS.has_feature("web"):
		JavaScriptBridge.get_interface("window").atmoDraws = draws

func _settle() -> void:
	# The LUT passes, then the radiance map the sky draws for ambient light and reflections, take a few frames to settle.
	for i in 12:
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

func _look(elevation: float, azimuth: float, fov: float) -> void:
	cam.position = Vector3(0, 2, 0)
	cam.fov = fov
	var d := _dir(elevation, azimuth)
	cam.look_at(cam.position + d, Vector3.UP if absf(d.y) < 0.99 else Vector3.RIGHT)

func _night(on: bool) -> void:
	moon.visible = on
	moon.light_energy = 0.2 if on else 0.0
	env.atmosphere_moon_enabled = on
	env.atmosphere_stars_intensity = 1.0 if on else 0.0
	env.atmosphere_milky_way_intensity = 1.0 if on else 0.0
	if on:
		_aim_light(moon, 32.0, 20.0)

func _apply(shot: String) -> void:
	var p: Array = SHOTS[shot]
	scenery.visible = p.size() >= 7 and p[6]
	_shafts(p.size() >= 8 and p[7])
	_aim_light(sun, p[0], p[1])
	_look(p[2], p[3], p[4])
	_night(p[5])

func _shafts(on: bool) -> void:
	sun.shadow_enabled = on
	env.atmosphere_shafts = 1.0 if on else 0.0

func _sweep(t: float, geo := false) -> void:
	_shafts(false)
	scenery.visible = geo
	_aim_light(sun, lerpf(SWEEP_FROM, SWEEP_TO, t), 0.0 if not geo else 20.0)
	if geo:
		_look(2.0, 0.0, 70.0)
	else:
		_look(8.0, 0.0, 75.0)
	_night(false)
	env.atmosphere_stars_intensity = 1.0

# Frame cost: the atmosphere on at the given quality (0 low .. 3 ultra), or off.
func _bench(quality: int, on: bool) -> void:
	_apply("geo_sunset" if bench_geo else "sunset")
	RenderingServer.environment_set_atmosphere_quality(quality)
	env.atmosphere_aerial_perspective = bench_aerial
	env.atmosphere_enabled = on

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
