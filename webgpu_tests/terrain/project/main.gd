extends Node3D

# Usage: godot --path proj -- --mode bench|shots|video|cracks|pop [--quality N] [--speed M] [--fov F] [--texel T]
var args := {}
var terrain
var cam: Camera3D
var sun: DirectionalLight3D
var env: Environment
var flight_a := 0.0
var speed := 250.0
var mode := "bench"
var frame := 0
var bench_q := 0
var bench_samples: Array = []
var bench_phase := "warm"
var bench_results := {}
var hide_baseline := false
var shot_index := 0
var ground_clearance := 40.0
var cam_alt_smooth := 0.0
var center := Vector2.ZERO
var radius := Vector2(1800, 1400)
var texel := 4.0
var hscale := 700.0
var out_dir := "/tmp/terrain_test_out"

func _parse():
	var a := OS.get_cmdline_user_args()
	var i := 0
	while i < a.size():
		if a[i].begins_with("--"):
			var k: String = a[i].substr(2)
			if i + 1 < a.size() and not a[i + 1].begins_with("--"):
				args[k] = a[i + 1]
				i += 1
			else:
				args[k] = "1"
		i += 1

func _ready():
	_parse()
	mode = args.get("mode", "bench")
	speed = float(args.get("speed", "250"))
	texel = float(args.get("texel", "4"))
	hscale = float(args.get("hscale", "700"))
	out_dir = args.get("out", out_dir)
	DirAccess.make_dir_recursive_absolute(out_dir)
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	if args.has("quality"):
		RenderingServer.terrain_set_quality(int(args["quality"]))
	print("terrain supported: ", RenderingServer.is_terrain_supported(), " quality: ", RenderingServer.terrain_get_quality())

	env = Environment.new()
	if mode == "cracks" or mode == "pop":
		env.background_mode = Environment.BG_COLOR
		env.background_color = Color(1, 0, 1)
		env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
		env.ambient_light_color = Color(0.6, 0.6, 0.6)
		env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	else:
		var sky := Sky.new()
		var psm := ProceduralSkyMaterial.new()
		psm.sky_top_color = Color(0.25, 0.45, 0.8)
		psm.sky_horizon_color = Color(0.65, 0.75, 0.85)
		psm.ground_horizon_color = Color(0.65, 0.75, 0.85)
		sky.sky_material = psm
		env.background_mode = Environment.BG_SKY
		env.sky = sky
		env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
		env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
		env.fog_enabled = true
		env.fog_light_color = Color(0.65, 0.75, 0.85)
		env.fog_density = 0.00025
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	sun = DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-38, -35, 0)
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 600.0
	sun.light_energy = 1.4
	add_child(sun)

	cam = Camera3D.new()
	cam.fov = float(args.get("fov", "100"))
	cam.far = 30000.0
	cam.near = 0.5
	add_child(cam)
	cam.make_current()

	_build_terrain()
	cam_alt_smooth = 300.0
	_place_camera(0.0)

func _tex(path: String) -> Texture2D:
	return ImageTexture.create_from_image(Image.load_from_file(path))

func _build_terrain():
	var img := Image.load_from_file("res://height.exr")
	terrain = HeightmapTerrain3D.new()
	terrain.heightmap = ImageTexture.create_from_image(img)
	terrain.height_scale = hscale
	terrain.texel_size = texel
	terrain.collision_downsample = int(args.get("down", "1"))
	var specs := [
		["sand", 4.0, false, 0, 0, 0, 0, 0, 0],
		["grass", 6.0, true, 0, 0, 5, 38, 4, 40],
		["rock", 5.0, true, 0, 0, 30, 90, 8, 40],
		["snow", 5.0, true, 360, 1000, 0, 55, 60, 12],
	]
	var arr: Array[TerrainLayer] = []
	for s in specs:
		var l := TerrainLayer.new()
		l.albedo = _tex("res://%s_albedo.png" % s[0])
		l.normal = _tex("res://%s_normal.png" % s[0])
		l.height_texture = _tex("res://%s_height.png" % s[0])
		l.tile_size = s[1]
		l.roughness = 0.9
		l.rule_enabled = s[2]
		if s[2]:
			if s[0] == "grass":
				l.rule_min_height = 15.0
				l.rule_max_height = 330.0
				l.rule_height_falloff = 40.0
				l.rule_min_slope = 0.0
				l.rule_max_slope = 28.0
				l.rule_slope_falloff = 8.0
			elif s[0] == "rock":
				l.rule_min_height = -1000.0
				l.rule_max_height = 1000.0
				l.rule_min_slope = 30.0
				l.rule_max_slope = 90.0
				l.rule_slope_falloff = 6.0
			else:
				l.rule_min_height = 400.0
				l.rule_max_height = 2000.0
				l.rule_height_falloff = 50.0
				l.rule_min_slope = 0.0
				l.rule_max_slope = 42.0
				l.rule_slope_falloff = 10.0
		arr.append(l)
	terrain.layers = arr
	add_child(terrain)
	var sz: Vector2 = terrain.get_terrain_size()
	radius = sz * 0.36
	print("terrain size ", sz, " height range ", terrain.get_height_range())

func _path_pos(a: float) -> Vector2:
	return Vector2(cos(a) * radius.x, sin(a * 1.37) * radius.y)

func _place_camera(dt: float):
	# Advance along the path at constant speed.
	var p0 := _path_pos(flight_a)
	var p1 := _path_pos(flight_a + 0.001)
	var dpda := p0.distance_to(p1) / 0.001
	flight_a += speed * dt / maxf(dpda, 1.0)
	var p := _path_pos(flight_a)
	var q := _path_pos(flight_a + 0.004)
	var fwd2 := (q - p).normalized()
	var best := -1e9
	for k in 6:
		var ahead := p + fwd2 * float(k) * 40.0
		best = maxf(best, terrain.get_height_at(Vector3(ahead.x, 0, ahead.y)))
	var target_alt: float = best + ground_clearance
	cam_alt_smooth = lerpf(cam_alt_smooth, target_alt, clampf(dt * 2.0, 0.0, 1.0)) if dt > 0.0 else target_alt
	cam_alt_smooth = maxf(cam_alt_smooth, terrain.get_height_at(Vector3(p.x, 0, p.y)) + 12.0)
	var pos := Vector3(p.x, cam_alt_smooth, p.y)
	var look := Vector3(q.x, cam_alt_smooth - 6.0, q.y)
	cam.global_position = pos
	cam.look_at(look, Vector3.UP)

func _process(delta):
	frame += 1
	match mode:
		"bench":
			_bench(delta)
		"shots":
			_shots(delta)
		"video":
			_video(delta)
		"cracks":
			_cracks(delta)
		"pop":
			_pop(delta)
		"collide":
			_collide(delta)

func _gpu_ms() -> float:
	return RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid())

func _pct(a: Array, p: float) -> float:
	var b := a.duplicate()
	b.sort()
	return b[int(clampf(p * (b.size() - 1), 0, b.size() - 1))]

func _bench(delta):
	_place_camera(1.0 / 60.0)
	if bench_phase == "warm":
		if frame > 90:
			bench_phase = "run"
			frame = 0
			bench_samples.clear()
		return
	if bench_phase == "run":
		if frame > 20:
			bench_samples.append(_gpu_ms())
		if frame >= 20 + int(args.get("frames", "500")):
			var key := "q%d" % RenderingServer.terrain_get_quality() if not hide_baseline else "off"
			var info: Dictionary = terrain.get_clipmap_info()
			bench_results[key] = [_pct(bench_samples, 0.1), _pct(bench_samples, 0.5), _pct(bench_samples, 0.9), info.get("triangles", 0), info.get("instances", 0), info.get("levels", 0)]
			print("RESULT ", key, " p10=%.3f med=%.3f p90=%.3f tris=%s inst=%s levels=%s" % bench_results[key])
			frame = 0
			bench_samples.clear()
			if hide_baseline:
				get_tree().quit()
				return
			bench_q += 1
			if bench_q > 3:
				hide_baseline = true
				terrain.visible = false
			else:
				RenderingServer.terrain_set_quality(bench_q)

func _save(name: String):
	var img := get_viewport().get_texture().get_image()
	img.save_png("%s/%s.png" % [out_dir, name])
	print("saved ", name)

func _shots(delta):
	var q := RenderingServer.terrain_get_quality()
	if frame == 3:
		RenderingServer.set_debug_generate_wireframes(true)
		flight_a = float(args.get("a", "0.4"))
		ground_clearance = 35.0
		_place_camera(0.0)
	if frame == 40:
		_save("low_alt_q%d" % q)
		# Ground level: layers and height blending.
		var p := cam.global_position
		cam.global_position = Vector3(p.x, terrain.get_height_at(p) + 2.2, p.z)
		cam.look_at(cam.global_position + cam.global_transform.basis.z * -10.0 + Vector3(0, -1.0, 0), Vector3.UP)
	if frame == 80:
		_save("ground_q%d" % q)
		# Mid altitude with the clipmap wireframe.
		var p2 := cam.global_position
		cam.global_position = Vector3(p2.x, terrain.get_height_at(p2) + 260.0, p2.z)
		cam.rotation_degrees = Vector3(-24, cam.rotation_degrees.y, 0)
		get_viewport().debug_draw = Viewport.DEBUG_DRAW_WIREFRAME
	if frame == 120:
		_save("wire_q%d" % q)
		get_viewport().debug_draw = Viewport.DEBUG_DRAW_DISABLED
		cam.fov = 75.0
		env.fog_enabled = false
		var c: Vector3 = Vector3(0, 0, 0)
		cam.global_position = Vector3(-1500, 2300, 3200)
		cam.look_at(c + Vector3(0, 350, 0), Vector3.UP)
	if frame == 160:
		_save("high_alt_q%d" % q)
		get_tree().quit()

func _video(delta):
	if frame < 3:
		return
	_place_camera(delta)
	if frame > int(args.get("frames", "480")):
		get_tree().quit()

func _count_cracks(img: Image) -> int:
	var w := img.get_width()
	var h := img.get_height()
	var bad := 0
	for x in range(0, w, 2):
		var seen := false
		for y in range(h):
			var c := img.get_pixel(x, y)
			var mag := c.r > 0.9 and c.g < 0.15 and c.b > 0.9
			if not mag:
				seen = true
			elif seen:
				bad += 1
	return bad

func _cracks(delta):
	get_window().size = Vector2i(640, 360)
	_place_camera(1.0 / 60.0 * 3.0)
	if frame % 6 == 0 and frame > 30:
		var img := get_viewport().get_texture().get_image()
		var c := _count_cracks(img)
		bench_samples.append(c)
		if c > 0:
			img.save_png("%s/crack_%d.png" % [out_dir, frame])
		print("frame ", frame, " crack pixels ", c)
	if frame > int(args.get("frames", "420")):
		var tot := 0
		for c in bench_samples:
			tot += c
		print("CRACKS total=", tot, " over ", bench_samples.size(), " frames")
		get_tree().quit()

# Pop test: render the same view either side of a ring snap and compare it with a control pair that moves the same
# distance without crossing any snap. A snap that moved a visible surface would show as a larger difference.
var pop_K := 0
var pop_step := 0
var pop_imgs: Array = []
var pop_wait := 0
const POP_DELTA := 0.0005
func _pop_pose(k: int, step: int) -> float:
	var base := 1024.0 + float(1 << k)
	match step:
		0: return base - POP_DELTA
		1: return base + POP_DELTA
		2: return base + 0.5 - POP_DELTA
		_: return base + 0.5 + POP_DELTA

func _pop(delta):
	if frame == 1:
		pop_K = int(args.get("kmin", "0"))
	get_window().size = Vector2i(960, 540)
	var xt := _pop_pose(pop_K, pop_step)
	var tx := (xt - 1024.0) * texel
	var tz := 0.3 * texel
	cam.global_position = Vector3(tx, terrain.get_height_at(Vector3(tx, 0, tz)) + 60.0, tz)
	cam.rotation_degrees = Vector3(-14.0, -90.0, 0.0)
	pop_wait += 1
	if pop_wait < 6:
		return
	pop_wait = 0
	pop_imgs.append(get_viewport().get_texture().get_image())
	pop_step += 1
	if pop_step == 4:
		var d1 := _img_diff(pop_imgs[0], pop_imgs[1])
		var d2 := _img_diff(pop_imgs[2], pop_imgs[3])
		print("POP K=%d across_snap: diff_pixels=%d max=%.3f | control: diff_pixels=%d max=%.3f" % [pop_K, d1[0], d1[1], d2[0], d2[1]])
		pop_imgs.clear()
		pop_step = 0
		pop_K += 1
		if pop_K > int(args.get("kmax", "8")):
			get_tree().quit()

func _img_diff(a: Image, b: Image) -> Array:
	var diff := 0
	var maxd := 0.0
	for y in a.get_height():
		for x in a.get_width():
			var ca := a.get_pixel(x, y)
			var cb := b.get_pixel(x, y)
			var d := absf(ca.r - cb.r) + absf(ca.g - cb.g) + absf(ca.b - cb.b)
			if d > 0.05:
				diff += 1
			maxd = maxf(maxd, d)
	return [diff, maxd]

func _collide(delta):
	if frame < 8:
		return
	var space := get_world_3d().direct_space_state
	var rng := RandomNumberGenerator.new()
	rng.seed = 5
	var worst := 0.0
	var worst_pos := Vector3.ZERO
	var misses := 0
	var n := 400
	var sz: Vector2 = terrain.get_terrain_size()
	for i in n:
		var p := Vector3(rng.randf_range(-sz.x * 0.49, sz.x * 0.49), 2000.0, rng.randf_range(-sz.y * 0.49, sz.y * 0.49))
		var q := PhysicsRayQueryParameters3D.create(p, p + Vector3(0, -3000, 0))
		var hit := space.intersect_ray(q)
		if hit.is_empty():
			misses += 1
			continue
		var h: float = terrain.get_height_at(p)
		var err: float = absf(hit.position.y - h)
		if err > worst:
			worst = err
			worst_pos = p
	print("COLLIDE engine=", ProjectSettings.get_setting("physics/3d/physics_engine"), " rays=", n, " misses=", misses, " worst_error_m=", worst, " at ", worst_pos)
	get_tree().quit()
