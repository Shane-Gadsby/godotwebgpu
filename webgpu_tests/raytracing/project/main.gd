extends Node3D
# Hardware ray tracing tier (native Vulkan Forward+, TASKS.md 2.71): GPU particles in the ray traced scene, and the colour
# reflections and global illumination give a surface the last frame did not show. Arguments after "--":
#   --case particles|offscreen   which scene
#   --count N                    particles (particles case), default 10000
#   --mode shots|bench           shots: settle each arm, screenshot it and print its metric; bench: interleave the arms
#   --out DIR                    where shots go
#   --features reflections,gi    offscreen case: which ray traced features run (default reflections)
#   --rounds N --block N         bench: rounds of every arm, frames per arm per round (the first quarter is skipped)
# The 3D renders at 1920 x 1080 in a quarter-size window (project.godot), so Xvfb's copy does not idle the GPU (trap 126).

var case_name := "particles"
var count := 10000
var mode := "shots"
var out_dir := "/tmp"
var features: PackedStringArray = ["reflections"]
var rounds := 6
var block := 60
var camera: Camera3D
var particles: GPUParticles3D
var arms: PackedStringArray = []
var metric_rect := Rect2()
var floor_node: MeshInstance3D


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	var i := 0
	while i < args.size():
		match args[i]:
			"--case":
				case_name = args[i + 1]
				i += 1
			"--count":
				count = int(args[i + 1])
				i += 1
			"--mode":
				mode = args[i + 1]
				i += 1
			"--out":
				out_dir = args[i + 1]
				i += 1
			"--features":
				features = args[i + 1].split(",")
				i += 1
			"--rounds":
				rounds = int(args[i + 1])
				i += 1
			"--block":
				block = int(args[i + 1])
				i += 1
		i += 1
	DirAccess.make_dir_recursive_absolute(out_dir)
	print("RT supported: ", get_viewport().is_raytracing_supported(), " adapter: ", RenderingServer.get_video_adapter_name())
	if not get_viewport().is_raytracing_supported():
		print("RT_UNSUPPORTED")
		get_tree().quit(2)
		return
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	_environment()
	if case_name == "particles":
		_particles_scene()
		arms = ["off", "on"] if mode == "bench" else ["raster", "off", "on"]
	else:
		_offscreen_scene()
		arms = ["off", "on"] if mode == "bench" else ["off", "on", "truth"]
	if mode == "bench":
		_bench()
	else:
		_shots()


func _mat(color: Color, rough: float, metal := 0.0) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = color
	m.roughness = rough
	m.metallic = metal
	return m


func _box(pos: Vector3, size: Vector3, mat: Material) -> MeshInstance3D:
	var mi := MeshInstance3D.new()
	var bm := BoxMesh.new()
	bm.size = size
	mi.mesh = bm
	mi.material_override = mat
	mi.position = pos
	add_child(mi)
	return mi


func _environment() -> void:
	var we := WorldEnvironment.new()
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = Sky.new()
	env.sky.sky_material = ProceduralSkyMaterial.new()
	env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	# Ray traced reflections and global illumination take the place of SSR and SSIL, so those must be on.
	env.ssr_enabled = true
	env.ssil_enabled = true
	we.environment = env
	add_child(we)
	camera = Camera3D.new()
	camera.fov = 70.0
	add_child(camera)


func _particles_scene() -> void:
	var floor_mesh := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(40, 40)
	floor_mesh.mesh = pm
	floor_mesh.material_override = _mat(Color(0.75, 0.75, 0.75), 1.0)
	add_child(floor_mesh)

	# The sun shines from behind the cloud towards the camera, so the cloud's shadow lands on floor the cloud does not cover.
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.light_energy = 1.5
	sun.rotation_degrees = Vector3(-55, 180, 0)
	add_child(sun)

	camera.position = Vector3(0, 7.5, 11)
	camera.look_at(Vector3(0, 0, 1.5))

	particles = GPUParticles3D.new()
	particles.amount = count
	particles.lifetime = 600.0
	particles.explosiveness = 1.0
	particles.visibility_aabb = AABB(Vector3(-4, -2, -4), Vector3(8, 4, 8))
	particles.position = Vector3(0, 3.0, 0)
	var process := ParticleProcessMaterial.new()
	process.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_BOX
	process.emission_box_extents = Vector3(2.0, 0.4, 2.0)
	process.gravity = Vector3.ZERO
	process.initial_velocity_min = 0.0
	process.initial_velocity_max = 0.0
	process.direction = Vector3(0, 1, 0)
	process.spread = 0.0
	particles.process_material = process
	var bm := BoxMesh.new()
	# About the same shadowed area at every count: a cube's side shrinks with the cube root of the count.
	var side := 0.25 * pow(1000.0 / float(count), 1.0 / 3.0)
	bm.size = Vector3(side, side, side)
	bm.material = _mat(Color(0.9, 0.5, 0.2), 0.6)
	particles.draw_pass_1 = bm
	add_child(particles)

	# The floor patch the cloud's shadow falls on (shifted towards the camera by the sun's slant).
	var shift := 3.0 / tan(deg_to_rad(55.0))
	metric_rect = _screen_rect([Vector3(-1.5, 0, shift - 1.2), Vector3(1.5, 0, shift - 1.2), Vector3(-1.5, 0, shift + 1.2), Vector3(1.5, 0, shift + 1.2)])


func _offscreen_scene() -> void:
	# A mirror-like floor, the camera looking down at it, and a red slab above the top of the picture: the floor shows the
	# slab's reflection, but the last frame never showed the slab.
	var floor_mesh := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(60, 60)
	floor_mesh.mesh = pm
	floor_mesh.material_override = _mat(Color(0.8, 0.8, 0.8), 0.03, 1.0)
	add_child(floor_mesh)
	floor_node = floor_mesh

	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.light_energy = 1.2
	sun.rotation_degrees = Vector3(-50, 30, 0)
	add_child(sun)

	camera.position = Vector3(0, 1.5, 0)
	camera.rotation_degrees = Vector3(-25, 0, 0)

	_box(Vector3(0, 6.0, -8.0), Vector3(10, 1.0, 4), _mat(Color(0.85, 0.08, 0.05), 0.6))
	var green := _mat(Color(0.1, 0.8, 0.15), 0.6)
	green.emission_enabled = true
	green.emission = Color(0.1, 0.9, 0.2)
	green.emission_energy_multiplier = 2.0
	_box(Vector3(-6.0, 5.0, -6.0), Vector3(2, 2, 2), green)
	# On screen, for comparison: this one is in the last frame, so its reflection comes from the picture as before.
	_box(Vector3(2.0, 0.5, -5.0), Vector3(1, 1, 1), _mat(Color(0.1, 0.2, 0.9), 0.5))
	metric_rect = Rect2(Vector2(0, 540), Vector2(1920, 540))


func _screen_rect(points: Array) -> Rect2:
	var r := Rect2(camera.unproject_position(points[0]), Vector2.ZERO)
	for p in points:
		r = r.expand(camera.unproject_position(p))
	return r


func _apply_arm(arm: String) -> void:
	var vp := get_viewport()
	for f in [Viewport.RAYTRACING_SHADOWS, Viewport.RAYTRACING_AMBIENT_OCCLUSION, Viewport.RAYTRACING_REFLECTIONS, Viewport.RAYTRACING_GLOBAL_ILLUMINATION]:
		vp.set_raytracing_quality(f, Viewport.RAYTRACING_QUALITY_OFF)
	if case_name == "particles":
		if arm != "raster":
			vp.set_raytracing_quality(Viewport.RAYTRACING_SHADOWS, Viewport.RAYTRACING_QUALITY_HIGH)
		particles.raytracing_enabled = arm == "on"
	else:
		# "truth": what a perfect mirror would show, the camera mirrored under the floor with the floor hidden, raster only.
		floor_node.visible = arm != "truth"
		camera.position = Vector3(0, -1.5 if arm == "truth" else 1.5, 0)
		camera.rotation_degrees = Vector3(25 if arm == "truth" else -25, 0, 0)
		if arm == "truth":
			return
		if features.has("reflections"):
			vp.set_raytracing_quality(Viewport.RAYTRACING_REFLECTIONS, Viewport.RAYTRACING_QUALITY_HIGH)
		if features.has("gi"):
			vp.set_raytracing_quality(Viewport.RAYTRACING_GLOBAL_ILLUMINATION, Viewport.RAYTRACING_QUALITY_HIGH)
		OS.set_environment("GODOT_RT_SKIP", "offscreen" if arm == "off" else "")


# Mean luminance of the patch (particles), or how red the lower half is (offscreen: red minus the mean of green and blue).
func _metric(img: Image) -> float:
	var r := Rect2i(metric_rect).intersection(Rect2i(0, 0, img.get_width(), img.get_height()))
	var sum := 0.0
	var n := 0
	for y in range(r.position.y, r.end.y, 4):
		for x in range(r.position.x, r.end.x, 4):
			var c := img.get_pixel(x, y)
			sum += c.get_luminance() if case_name == "particles" else c.r - 0.5 * (c.g + c.b)
			n += 1
	return sum / max(n, 1)


func _shots() -> void:
	for arm in arms:
		_apply_arm(arm)
		for f in 90:
			await RenderingServer.frame_post_draw
		var img := get_viewport().get_texture().get_image()
		if arm == "truth":
			img.flip_y()
		img.save_png(out_dir.path_join("%s_%s.png" % [case_name, arm]))
		print("METRIC %s %s %.5f rect=%s" % [case_name, arm, _metric(img), str(metric_rect)])
	print("RT_DONE")
	get_tree().quit()


func _bench() -> void:
	var vp_rid := get_viewport().get_viewport_rid()
	for round in rounds:
		for arm in arms:
			_apply_arm(arm)
			var sum := 0.0
			var n := 0
			for f in block:
				await RenderingServer.frame_post_draw
				if f >= block / 4:
					sum += RenderingServer.viewport_get_measured_render_time_gpu(vp_rid)
					n += 1
			print("BENCH %s count=%d round=%d arm=%s gpu_ms=%.4f" % [case_name, count, round, arm, sum / n])
	print("RT_DONE")
	get_tree().quit()
