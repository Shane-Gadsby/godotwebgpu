extends Node3D
# FSR 3 frame generation test scene (webgpu_notes/TASKS.md 2.87): a deterministic camera path down a road with the things
# interpolation finds hard (thin fence rails, power lines against the sky, a dashed centre line, a HUD label), and the
# bookkeeping to time it. Arguments, after `--`: --fg=off|2x  --scaling=native|fsr3  --speed=<m/s>  --load=0|1|2
# --frames=<n> --warm=<n>  --out=<file>.  The camera's time is the sum of the frames' deltas, so `--fixed-fps N` makes the
# path identical whatever the frame rate (a 60 Hz run with frame generation against a 120 Hz run without it).
# Prints one `RESULT key=value ...` line, and writes it to --out as well.

var args := {}
var camera: Camera3D
var label: Label
var bar: ColorRect
var t := 0.0
var frame := 0
var warm := 120
var frames := 600
var speed := 60.0
var stamps := PackedInt64Array()
var gpu_ms := PackedFloat64Array()
var cpu_ms := PackedFloat64Array()
var stats_seen := {}
var fg_ms := PackedFloat64Array() # GODOT_UPSCALER_TIMING=1: the interpolation's GPU time, from the timestamps around it.
var out_path := ""

func _arg(key: String, default: String) -> String:
	return args.get(key, default)

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--") and a.contains("="):
			var kv := a.substr(2).split("=", true, 1)
			args[kv[0]] = kv[1]
	warm = int(_arg("warm", "120"))
	frames = int(_arg("frames", "600"))
	speed = float(_arg("speed", "60"))
	out_path = _arg("out", "")
	var load_level := int(_arg("load", "0"))
	_build_world(load_level)
	var vp := get_viewport()
	vp.scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR3 if _arg("scaling", "native") == "fsr3" else Viewport.SCALING_3D_MODE_BILINEAR
	vp.fsr3_quality = Viewport.FSR3_QUALITY_QUALITY
	var fg := _arg("fg", "2x")
	if fg == "dlss":
		# DLSS frame generation, through the same presenter (needs dlss=yes and the rel libraries): a pacing regression check.
		if not RenderingServer.is_dlss_frame_generation_supported():
			print("RESULT unsupported=1")
			get_tree().quit(2)
			return
		vp.scaling_3d_mode = Viewport.SCALING_3D_MODE_DLSS
		vp.dlss_quality = Viewport.DLSS_QUALITY_DLAA
		vp.dlss_frame_generation = Viewport.DLSS_FRAME_GENERATION_2X
	elif fg == "2x":
		if not RenderingServer.is_fsr3_frame_generation_supported():
			print("RESULT unsupported=1")
			get_tree().quit(2)
			return
		vp.fsr3_frame_generation = Viewport.FSR3_FRAME_GENERATION_2X
	RenderingServer.viewport_set_measure_render_time(vp.get_viewport_rid(), true)

func _build_world(load_level: int) -> void:
	var rng := RandomNumberGenerator.new()
	rng.seed = 142
	var length := 4000.0
	camera = Camera3D.new()
	camera.far = 1500.0
	camera.fov = 75.0
	add_child(camera)
	var layer := CanvasLayer.new()
	add_child(layer)
	label = Label.new()
	label.position = Vector2(16, 12)
	label.add_theme_font_size_override("font_size", 28)
	label.add_theme_color_override("font_outline_color", Color.BLACK)
	label.add_theme_constant_override("outline_size", 6)
	layer.add_child(label)
	bar = ColorRect.new()
	bar.color = Color(1, 0.2, 0.1)
	bar.size = Vector2(24, 24)
	bar.position = Vector2(16, 60)
	layer.add_child(bar)

	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	var sky := Sky.new()
	sky.sky_material = ProceduralSkyMaterial.new()
	env.sky = sky
	env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	if load_level >= 1:
		env.ssao_enabled = true
		env.glow_enabled = true
		env.volumetric_fog_enabled = true
		env.volumetric_fog_density = 0.004
	if load_level >= 2:
		env.ssil_enabled = true
		env.ssr_enabled = true
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-35, -25, 0)
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 250.0
	add_child(sun)

	# Road: noise asphalt on a long quad.
	var noise := FastNoiseLite.new()
	noise.frequency = 0.08
	var tex := ImageTexture.create_from_image(noise.get_image(256, 256))
	var asphalt := StandardMaterial3D.new()
	asphalt.albedo_texture = tex
	asphalt.albedo_color = Color(0.45, 0.45, 0.47)
	asphalt.uv1_scale = Vector3(6, length / 6.0, 1)
	asphalt.roughness = 0.7
	var road := MeshInstance3D.new()
	var quad := PlaneMesh.new()
	quad.size = Vector2(24, length)
	road.mesh = quad
	road.material_override = asphalt
	road.position = Vector3(0, 0, -length * 0.5 + 100)
	add_child(road)
	var grass := MeshInstance3D.new()
	var gq := PlaneMesh.new()
	gq.size = Vector2(1200, length)
	grass.mesh = gq
	var gm := StandardMaterial3D.new()
	gm.albedo_color = Color(0.2, 0.32, 0.15)
	grass.material_override = gm
	grass.position = Vector3(0, -0.05, -length * 0.5 + 100)
	add_child(grass)

	var white := StandardMaterial3D.new()
	white.albedo_color = Color(0.95, 0.95, 0.9)
	var dark := StandardMaterial3D.new()
	dark.albedo_color = Color(0.25, 0.22, 0.2)
	var steel := StandardMaterial3D.new()
	steel.albedo_color = Color(0.5, 0.5, 0.55)
	steel.metallic = 0.6
	steel.roughness = 0.4

	_multi(BoxMesh.new(), Vector3(0.25, 0.01, 3.0), white, _line_transforms(length, 9.0, 0.0, 0.02))
	_multi(BoxMesh.new(), Vector3(0.2, 0.01, 4000.0), white, [Transform3D(Basis(), Vector3(-11, 0.02, -length * 0.5 + 100)), Transform3D(Basis(), Vector3(11, 0.02, -length * 0.5 + 100))])
	# Fence: posts and two thin rails a side.
	var posts: Array = []
	var rails: Array = []
	var z := 100.0
	while z > 100.0 - length:
		for side in [-13.0, 13.0]:
			posts.append(Transform3D(Basis(), Vector3(side, 0.6, z)))
			rails.append(Transform3D(Basis(), Vector3(side, 0.45, z - 1.5)))
			rails.append(Transform3D(Basis(), Vector3(side, 0.95, z - 1.5)))
		z -= 3.0
	_multi(BoxMesh.new(), Vector3(0.12, 1.2, 0.12), dark, posts)
	_multi(BoxMesh.new(), Vector3(0.03, 0.04, 3.0), steel, rails)
	# Buildings, with colours per instance.
	var buildings: Array = []
	var colors: Array = []
	z = 80.0
	while z > 100.0 - length:
		for side in [-1.0, 1.0]:
			var h := rng.randf_range(8.0, 60.0)
			var w := rng.randf_range(12.0, 30.0)
			var d := rng.randf_range(15.0, 40.0)
			var b := Basis().scaled(Vector3(w, h, d))
			buildings.append(Transform3D(b, Vector3(side * (28.0 + w * 0.5 + rng.randf_range(0, 20)), h * 0.5, z)))
			colors.append(Color.from_hsv(rng.randf(), rng.randf_range(0.05, 0.3), rng.randf_range(0.5, 0.9)))
		z -= rng.randf_range(25.0, 55.0)
	var bmat := StandardMaterial3D.new()
	bmat.vertex_color_use_as_albedo = true
	bmat.albedo_texture = _window_texture()
	bmat.uv1_scale = Vector3(3, 6, 1)
	_multi(BoxMesh.new(), Vector3(1, 1, 1), bmat, buildings, colors)
	# Power lines: poles every 40 m on one side, three wires a span, thin enough to break.
	var poles: Array = []
	var wires: Array = []
	z = 100.0
	while z > 100.0 - length:
		poles.append(Transform3D(Basis(), Vector3(-16, 6.0, z)))
		for k in [-1.2, 0.0, 1.2]:
			wires.append(Transform3D(Basis(), Vector3(-16 + k, 11.5 - abs(k) * 0.1, z - 20.0)))
		z -= 40.0
	_multi(BoxMesh.new(), Vector3(0.35, 12.0, 0.35), dark, poles)
	_multi(BoxMesh.new(), Vector3(0.02, 0.02, 40.0), dark, wires)

func _window_texture() -> ImageTexture:
	var img := Image.create(64, 64, false, Image.FORMAT_RGBA8)
	img.fill(Color(0.7, 0.7, 0.7))
	for y in range(4, 60, 8):
		for x in range(4, 60, 10):
			var lit := ((x * 7 + y * 13) % 5) == 0
			for yy in 5:
				for xx in 6:
					img.set_pixel(x + xx, y + yy, Color(1.0, 0.9, 0.5) if lit else Color(0.15, 0.2, 0.3))
	img.generate_mipmaps()
	return ImageTexture.create_from_image(img)

func _line_transforms(length: float, step: float, x: float, y: float) -> Array:
	var out: Array = []
	var z := 100.0
	while z > 100.0 - length:
		out.append(Transform3D(Basis(), Vector3(x, y, z)))
		z -= step
	return out

func _multi(mesh: Mesh, size: Vector3, material: Material, transforms: Array, colors: Array = []) -> void:
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.use_colors = not colors.is_empty()
	if mesh is BoxMesh:
		(mesh as BoxMesh).size = Vector3.ONE if not colors.is_empty() else size
	mm.mesh = mesh
	mm.instance_count = transforms.size()
	for i in transforms.size():
		mm.set_instance_transform(i, transforms[i])
		if mm.use_colors:
			mm.set_instance_color(i, colors[i])
	var mi := MultiMeshInstance3D.new()
	mi.multimesh = mm
	mi.material_override = material
	mi.custom_aabb = AABB(Vector3(-1000, -10, -4500), Vector3(2000, 100, 5000))
	add_child(mi)

func _process(delta: float) -> void:
	t += delta
	var z := 90.0 - speed * t
	camera.position = Vector3(sin(t * 0.3) * 1.5, 1.8 + 0.1 * sin(t * 0.7), z)
	camera.rotation = Vector3(0.02 * sin(t * 0.5), 0.05 * sin(t * 0.4), 0.0)
	# What the HUD shows depends on the camera's time only, so a 60 Hz run and a 120 Hz run of the same path draw the same
	# pixels at the same moment (the quality check compares them).
	label.text = "HUD %.1f s" % t
	bar.position.x = 16 + fmod(t * 300.0, 400.0)
	var now := Time.get_ticks_usec()
	if frame >= warm:
		stamps.append(now)
		gpu_ms.append(RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid()))
		cpu_ms.append(RenderingServer.viewport_get_measured_render_time_cpu(get_viewport().get_viewport_rid()))
		if OS.get_environment("GODOT_UPSCALER_TIMING") == "1":
			var rd := RenderingServer.get_rendering_device()
			var begin := -1
			var end := -1
			for i in rd.get_captured_timestamps_count():
				var n := rd.get_captured_timestamp_name(i)
				if n == "Frame generation begin":
					begin = i
				elif n == "Frame generation end":
					end = i
			if begin >= 0 and end > begin:
				fg_ms.append((rd.get_captured_timestamp_gpu_time(end) - rd.get_captured_timestamp_gpu_time(begin)) / 1.0e6)
		var s := RenderingServer.get_dlss_frame_generation_statistics() if _arg("fg", "2x") == "dlss" else RenderingServer.get_fsr3_frame_generation_statistics()
		if not s.is_empty():
			stats_seen = s
	frame += 1
	if frame >= warm + frames:
		_finish()

var finished := false

func _finish() -> void:
	if finished:
		return
	finished = true
	var intervals := PackedFloat64Array()
	for i in range(1, stamps.size()):
		intervals.append((stamps[i] - stamps[i - 1]) / 1000.0)
	var line := "RESULT fg=%s scaling=%s load=%s frames=%d" % [_arg("fg", "2x"), _arg("scaling", "native"), _arg("load", "0"), stamps.size()]
	line += " real_interval_mean_ms=%.3f real_interval_std_ms=%.3f gpu_ms=%.3f" % [_mean(intervals), _std(intervals), _mean(gpu_ms)]
	if not fg_ms.is_empty():
		var sorted := fg_ms.duplicate()
		sorted.sort()
		line += " fg_passes_median_ms=%.3f" % sorted[sorted.size() / 2]
	if not stats_seen.is_empty():
		line += " presented_fps=%.1f real_fps=%.1f latency_ms=%.2f" % [stats_seen.get("presented_fps", 0), stats_seen.get("real_fps", 0), stats_seen.get("latency_ms", 0)]
	print(line)
	if out_path != "":
		var f := FileAccess.open(out_path, FileAccess.WRITE)
		if f:
			f.store_line(line)
	get_tree().quit(0)

func _mean(a: PackedFloat64Array) -> float:
	if a.is_empty():
		return 0.0
	var s := 0.0
	for v in a:
		s += v
	return s / a.size()

func _std(a: PackedFloat64Array) -> float:
	if a.size() < 2:
		return 0.0
	var m := _mean(a)
	var s := 0.0
	for v in a:
		s += (v - m) * (v - m)
	return sqrt(s / (a.size() - 1))
