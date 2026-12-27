extends Node3D
# Hardware ray tracing tier (native Vulkan Forward+, TASKS.md 2.71): GPU particles in the ray traced scene, the colour
# reflections and global illumination give a surface the last frame did not show, alpha tested leaves in reflections,
# omni and spot lights on off screen hits, and what the off screen hits' shadow rays cost. Arguments after "--":
#   --case particles|offscreen|foliage|night|nightspec|sunspec|hittex|gishadow|gi|ao|refl|visrange|noenv|alphaleak
#                                which scene
#                                (visrange: which hidden casters ray traced shadows leave out; noenv: ray traced
#                                shadows in a world with no WorldEnvironment; alphaleak: the video memory an
#                                animated alpha tested mesh takes over time)
#   --roughness R|gradient       refl case: the floor's roughness (default 0.2), or a gradient from 0 at x = -4 m to 1 at
#                                x = 4 m (repeating every 8 m), for seams where a filter switches by roughness. An arm of
#                                quality "rmap" (put it last) then renders the floor unshaded with its roughness as grey and
#                                everything else red against a blue background: the roughness of each pixel, for gi_metrics.py
#   --count N                    particles (particles case), default 10000
#   --mode shots|bench           shots: settle each arm, screenshot it and print its metric; bench: interleave the arms
#   --out DIR                    where shots go
#   --features reflections,gi    offscreen, foliage and night cases: which ray traced features run (default reflections)
#   --quality low|medium|high|ultra   of those features (default high)
#   --control x                  the off arm sets GODOT_RT_SKIP=x instead of the case's own control
#   --arms a,b                   only these arms, in this order
#   --scene offscreen            gishadow case: its arms in the offscreen case's scene
#   --rounds N --block N         bench: rounds of every arm, frames per arm per round (the first quarter is skipped)
#   --gi-arms SPEC               gi, ao and refl cases: their arms, "name@quality@tune@skip|..." (tune: GODOT_RT_TUNE_GI's
#                                value, GODOT_RT_TUNE_AO's or GODOT_RT_TUNE_REFLECTIONS'; skip: GODOT_RT_SKIP's; quality off turns the
#                                feature and its screen space twin off: the picture without indirect light or occlusion)
#   --frames N                   gi and ao cases, shots: frames of the camera path after the still (default 48)
#   --ao-intensity X             ao case: the Environment's SSAO intensity (default 4)
#   --stills N                   gi and ao cases, shots: N more frames of the still, held, written as <arm>_stillNN.raw;
#                                gi_metrics.py averages them into the still, the converged look without the noise
#                                An arm's fifth field, "name@quality@tune@skip@hold", holds the camera that many frames at
#                                each step of the path (and 600 for the still): with a long history and many samples, a
#                                converged picture to measure the others against (the ao case's truth arm).
#                                A sixth field, "name@quality@tune@skip@hold@upscaler", renders the arm with DLSS Super
#                                Resolution ("dlss") or DLSS Ray Reconstruction ("rr", GODOT_RT_TUNE_GI=rrfilter=1 filters
#                                the GI with our denoiser first, as before it was passed through); empty is native.
# The 3D renders at 1920 x 1080 in a quarter-size window (project.godot), so Xvfb's copy does not idle the GPU (trap 126).

var case_name := "particles"
var count := 10000
var mode := "shots"
var out_dir := "/tmp"
var features: PackedStringArray = ["reflections"]
var quality := Viewport.RAYTRACING_QUALITY_HIGH
var gishadow_scene := "gishadow"
var arms_override: PackedStringArray = []
var control_override := ""
var world_env: WorldEnvironment
var full_image: Image
var rounds := 6
var block := 60
var camera: Camera3D
var particles: GPUParticles3D
var arms: PackedStringArray = []
var occluder: MeshInstance3D # visrange and noenv: the box over the floor.
var occluder_parent: MeshInstance3D
var metric_rect := Rect2()
var floor_node: MeshInstance3D
var gi_arms := {} # gi case: arm name -> [quality, GODOT_RT_TUNE_GI value].
var motion_frames := 48
var extra_stills := 0
var ao_intensity := 4.0
var floor_roughness := 0.2 # Below 0: the gradient.
var refl_floor: MeshInstance3D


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
			"--control":
				control_override = args[i + 1]
				i += 1
			"--arms":
				arms_override = args[i + 1].split(",")
				i += 1
			"--scene":
				gishadow_scene = args[i + 1]
				i += 1
			"--quality":
				quality = {"low": Viewport.RAYTRACING_QUALITY_LOW, "medium": Viewport.RAYTRACING_QUALITY_MEDIUM, "high": Viewport.RAYTRACING_QUALITY_HIGH, "ultra": Viewport.RAYTRACING_QUALITY_ULTRA}[args[i + 1]]
				i += 1
			"--rounds":
				rounds = int(args[i + 1])
				i += 1
			"--block":
				block = int(args[i + 1])
				i += 1
			"--gi-arms":
				for spec in args[i + 1].split("|"):
					var parts := spec.split("@")
					gi_arms[parts[0]] = [parts[1], parts[2] if parts.size() > 2 else "", parts[3] if parts.size() > 3 else "", int(parts[4]) if parts.size() > 4 else 1, parts[5] if parts.size() > 5 else ""]
					arms.append(parts[0])
				i += 1
			"--roughness":
				floor_roughness = -1.0 if args[i + 1] == "gradient" else float(args[i + 1])
				i += 1
			"--frames":
				motion_frames = int(args[i + 1])
				i += 1
			"--ao-intensity":
				ao_intensity = float(args[i + 1])
				i += 1
			"--stills":
				extra_stills = int(args[i + 1])
				i += 1
		i += 1
	DirAccess.make_dir_recursive_absolute(out_dir)
	print("RT supported: ", get_viewport().is_raytracing_supported(), " adapter: ", RenderingServer.get_video_adapter_name())
	print("RR_SUPPORTED ", RenderingServer.is_dlss_ray_reconstruction_supported())
	if not get_viewport().is_raytracing_supported():
		print("RT_UNSUPPORTED")
		get_tree().quit(2)
		return
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	_environment()
	if case_name == "gi" or case_name == "ao" or case_name == "refl":
		if case_name == "gi":
			_gi_scene()
		elif case_name == "ao":
			_ao_scene()
		else:
			_refl_scene()
		if mode == "bench":
			_bench()
		else:
			_gi_shots()
		return
	if case_name == "alphaleak":
		_alphaleak()
		return
	if case_name == "visrange" or case_name == "noenv":
		_occluder_scene()
		if case_name == "noenv":
			arms = ["open", "shown"]
		else:
			arms = ["open", "shown", "near", "far", "parent", "nested", "parentgone"]
	elif case_name == "particles":
		_particles_scene()
		arms = ["off", "on"] if mode == "bench" else ["raster", "off", "on"]
	elif case_name == "gishadow":
		if gishadow_scene == "offscreen":
			_offscreen_scene()
		else:
			_gishadow_scene()
		# full: a shadow ray per off screen hit and light; shared: once per pixel; none: no shadow rays; full2: full again, the
		# noise floor of the comparison; noshade: off screen shading off (the cost before it).
		arms = ["noshade", "full", "shared", "none"] if mode == "bench" else ["full", "full2", "shared", "none"]
	else:
		if case_name == "foliage":
			_foliage_scene()
		elif case_name == "night" or case_name == "nightspec":
			_night_scene()
		elif case_name == "sunspec" or case_name == "hittex":
			_sunspec_scene()
		else:
			_offscreen_scene()
		arms = ["off", "on"] if mode == "bench" else ["off", "on", "truth"]
	if not arms_override.is_empty():
		arms = arms_override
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
	if case_name == "noenv":
		we.free()
	else:
		add_child(we)
		world_env = we
	camera = Camera3D.new()
	camera.fov = 70.0
	add_child(camera)


# A box between a sun that shines straight down and the floor. The camera sees the floor under it, not through it.
func _occluder_scene() -> void:
	var floor_mesh := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(40, 40)
	floor_mesh.mesh = pm
	floor_mesh.material_override = _mat(Color(0.75, 0.75, 0.75), 1.0)
	add_child(floor_mesh)

	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.light_energy = 1.5
	sun.rotation_degrees = Vector3(-90, 0, 0)
	add_child(sun)

	camera.position = Vector3(0, 5, 8)
	camera.look_at(Vector3.ZERO)

	# The visibility parent of some arms, under the floor where it neither shows nor shades.
	occluder_parent = _box(Vector3(0, -5, 0), Vector3.ONE, _mat(Color.WHITE, 1.0))
	occluder = _box(Vector3(0, 3, 0), Vector3(3, 0.2, 3), _mat(Color.WHITE, 1.0))
	metric_rect = _screen_rect([Vector3(-0.7, 0, -0.7), Vector3(0.7, 0, -0.7), Vector3(-0.7, 0, 0.7), Vector3(0.7, 0, 0.7)])


# open: no box. shown: the box. near, far: the box outside its visibility range (the camera is about 9 m away).
# parent, nested: hidden by a visibility parent that is shown (nested: with a range of its own too). parentgone: the parent
# is too close to show, so the box is back and must shade.
func _apply_occluder_arm(arm: String) -> void:
	occluder.visible = arm != "open"
	occluder.visibility_range_begin = 100.0 if arm == "near" else 0.0
	occluder.visibility_range_end = 2.0 if arm == "far" else (1000.0 if arm == "nested" else 0.0)
	occluder_parent.visibility_range_begin = 100.0 if arm == "parentgone" else 2.0
	var under := arm == "parent" or arm == "nested" or arm == "parentgone"
	occluder.visibility_parent = occluder.get_path_to(occluder_parent) if under else NodePath()


# An alpha scissored mesh with a blend shape that moves every frame, under ray traced shadows: its alpha data (indices and
# attributes) does not change, so the video memory in use must stay where it is.
func _alphaleak() -> void:
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.rotation_degrees = Vector3(-70, 20, 0)
	add_child(sun)
	camera.position = Vector3(0, 3, 4)
	camera.look_at(Vector3.ZERO)

	var plane := PlaneMesh.new()
	plane.size = Vector2(3, 3)
	plane.subdivide_width = 100
	plane.subdivide_depth = 100
	var arrays := plane.get_mesh_arrays()
	var moved := PackedVector3Array()
	for v in arrays[Mesh.ARRAY_VERTEX]:
		moved.append(v + Vector3(0, 0.3 * sin(v.x * 3.0), 0))
	var shape := []
	shape.resize(Mesh.ARRAY_MAX)
	shape[Mesh.ARRAY_VERTEX] = moved
	shape[Mesh.ARRAY_NORMAL] = arrays[Mesh.ARRAY_NORMAL]
	shape[Mesh.ARRAY_TANGENT] = arrays[Mesh.ARRAY_TANGENT]
	var mesh := ArrayMesh.new()
	mesh.add_blend_shape("wave")
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays, [shape])
	var mat := _mat(Color.WHITE, 1.0)
	mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
	mat.albedo_texture = _leaf_texture()
	mesh.surface_set_material(0, mat)
	var instance := MeshInstance3D.new()
	instance.mesh = mesh
	instance.position.y = 0.8
	add_child(instance)
	_box(Vector3(0, -0.1, 0), Vector3(10, 0.2, 10), _mat(Color.GRAY, 1.0))

	get_viewport().set_raytracing_quality(Viewport.RAYTRACING_SHADOWS, Viewport.RAYTRACING_QUALITY_HIGH)
	var start := 0
	for f in 160:
		instance.set_blend_shape_value(0, 0.5 + 0.5 * sin(f * 0.2))
		await RenderingServer.frame_post_draw
		if f == 40:
			start = RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_BUFFER_MEM_USED)
	var grown: int = RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_BUFFER_MEM_USED) - start
	print("METRIC alphaleak grown %d bytes" % grown)
	print("RT_DONE")
	get_tree().quit()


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


# A leaf card texture: green disks on nothing, so an alpha tested card is mostly holes.
func _leaf_texture() -> ImageTexture:
	var img := Image.create(128, 128, false, Image.FORMAT_RGBA8)
	img.fill(Color(0.6, 0.1, 0.6, 0.0)) # Magenta under the holes: a wrong average shows.
	for cy in 4:
		for cx in 4:
			var center := Vector2(16 + cx * 32, 16 + cy * 32)
			for y in range(int(center.y) - 13, int(center.y) + 13):
				for x in range(int(center.x) - 13, int(center.x) + 13):
					if Vector2(x, y).distance_to(center) < 12.0:
						img.set_pixel(x, y, Color(0.15, 0.75, 0.1, 1.0))
	return ImageTexture.create_from_image(img)


func _foliage_scene() -> void:
	# The mirror floor of the offscreen case under a cut-out plant: crossed leaf cards (StandardMaterial3D, alpha scissor),
	# their lower part on screen and their tops above it, in front of a grey wall. Before reflections tested alpha the
	# rays went through the cards to the wall; now they stop at the leaves.
	_offscreen_floor()
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.light_energy = 1.2
	sun.rotation_degrees = Vector3(-50, 30, 0)
	add_child(sun)
	camera.position = Vector3(0, 1.5, 0)
	camera.rotation_degrees = Vector3(-25, 0, 0)
	_box(Vector3(0, 3.0, -9.0), Vector3(14, 6, 0.5), _mat(Color(0.5, 0.5, 0.5), 0.8))
	var leaf := StandardMaterial3D.new()
	leaf.albedo_texture = _leaf_texture()
	leaf.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
	leaf.alpha_scissor_threshold = 0.5
	leaf.cull_mode = BaseMaterial3D.CULL_DISABLED
	leaf.roughness = 0.8
	for k in 3:
		var mi := MeshInstance3D.new()
		var qm := QuadMesh.new()
		qm.size = Vector2(2.4, 3.2)
		mi.mesh = qm
		mi.material_override = leaf
		mi.position = Vector3(0, 1.6, -4.5)
		mi.rotation_degrees = Vector3(0, k * 60.0, 0)
		add_child(mi)
	metric_rect = Rect2(Vector2(560, 560), Vector2(800, 520))


func _night_scene() -> void:
	# The offscreen case at night: no sun, a black sky with next to no ambient light, and the red slab above the picture lit
	# only by an omni light under it and the green box by a spot light, both off screen. Before, off screen hits had
	# ambient and directional light only, so the floor reflected black there.
	_offscreen_floor()
	var env := world_env.environment
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0, 0, 0)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.02, 0.02, 0.03)
	env.ambient_light_energy = 1.0
	env.reflected_light_source = Environment.REFLECTION_SOURCE_DISABLED
	camera.position = Vector3(0, 1.5, 0)
	camera.rotation_degrees = Vector3(-25, 0, 0)
	_box(Vector3(0, 6.0, -8.0), Vector3(10, 1.0, 4), _mat(Color(0.85, 0.08, 0.05), 0.6))
	var lamp := OmniLight3D.new()
	lamp.position = Vector3(0, 4.3, -8.0)
	lamp.omni_range = 6.0
	lamp.light_energy = 4.0
	lamp.shadow_enabled = true
	add_child(lamp)
	_box(Vector3(-6.0, 5.0, -6.0), Vector3(2, 2, 2), _mat(Color(0.1, 0.8, 0.15), 0.6))
	var spot := SpotLight3D.new()
	spot.position = Vector3(-6.0, 2.0, -3.0)
	spot.look_at_from_position(spot.position, Vector3(-6.0, 5.0, -6.0))
	spot.spot_range = 8.0
	spot.spot_angle = 30.0
	spot.light_energy = 6.0
	add_child(spot)
	metric_rect = Rect2(Vector2(0, 540), Vector2(1920, 540))
	if case_name == "nightspec":
		# The slab's underside where the floor mirrors it, on a floor that reflects all of it, so the truth render (which sees
		# the slab directly) is what a perfect reflection would be.
		_white_mirror()
		metric_rect = _screen_rect([Vector3(-5, -5.5, -10), Vector3(5, -5.5, -10), Vector3(-5, -5.5, -6), Vector3(5, -5.5, -6)])


func _sunspec_scene() -> void:
	# A sunlit face above the picture, facing the camera, with the sun low behind the camera at the angle that puts its
	# highlight where the mirror floor shows the face (sunspec: a glossy red face; hittex: a matte face with a checker
	# texture, whose squares a texture's average colour cannot show).
	_offscreen_floor()
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.light_energy = 1.5
	sun.rotation_degrees = Vector3(-43, 0, 0)
	add_child(sun)
	camera.position = Vector3(0, 1.5, 0)
	camera.rotation_degrees = Vector3(-25, 0, 0)
	var mat: StandardMaterial3D
	if case_name == "hittex":
		mat = _mat(Color(1, 1, 1), 1.0)
		mat.albedo_texture = _checker_texture()
	else:
		mat = _mat(Color(0.85, 0.08, 0.05), 0.3)
	_box(Vector3(0, 6.0, -8.5), Vector3(10, 3.0, 1.0), mat)
	# The face where the floor mirrors it, on a floor that reflects all of it (see nightspec).
	_white_mirror()
	metric_rect = _screen_rect([Vector3(-5, -4.5, -8), Vector3(5, -4.5, -8), Vector3(-5, -7.5, -8), Vector3(5, -7.5, -8)])


func _white_mirror() -> void:
	floor_node.material_override = _mat(Color(1, 1, 1), 0.03, 1.0)


# Red and white squares, 16 by 16 of them.
func _checker_texture() -> ImageTexture:
	var img := Image.create(256, 256, false, Image.FORMAT_RGBA8)
	for y in 256:
		for x in 256:
			img.set_pixel(x, y, Color(0.9, 0.9, 0.9) if ((x / 16) + (y / 16)) % 2 == 0 else Color(0.8, 0.1, 0.05))
	img.generate_mipmaps()
	return ImageTexture.create_from_image(img)


func _gishadow_scene() -> void:
	# Global illumination whose bounce rays mostly hit what the picture does not show: the camera faces the shaded side of a
	# wall (the sun is behind it), so the wall is lit only by light bounced off the floor, much of it the floor behind the
	# camera, and a roof over the camera's back shades part of that floor. Whether those off screen floor points are in the
	# roof's shadow is what the hits' shadow rays decide.
	var floor_mesh := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(60, 60)
	floor_mesh.mesh = pm
	floor_mesh.material_override = _mat(Color(0.8, 0.75, 0.6), 1.0)
	add_child(floor_mesh)
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.light_energy = 1.5
	sun.rotation_degrees = Vector3(-50, 180, 0)
	add_child(sun)
	camera.position = Vector3(0, 1.5, 0)
	camera.rotation_degrees = Vector3(-5, 0, 0)
	_box(Vector3(0, 2.0, -4.0), Vector3(10, 4, 0.3), _mat(Color(0.8, 0.8, 0.8), 1.0))
	_box(Vector3(0, 3.0, 5.0), Vector3(14, 0.3, 8), _mat(Color(0.8, 0.3, 0.2), 1.0))
	metric_rect = Rect2(Vector2(0, 0), Vector2(1920, 1080))


func _gi_scene() -> void:
	# A room open to the sky at the front, lit by a low sun through the opening, so most of what the camera sees is lit by
	# light bounced off the floor and the coloured walls. Thin pillars and a box in front of the back wall give depth and
	# normal edges, where an upsample that ignores them bleeds one surface's light onto another.
	var floor_mesh := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(40, 40)
	floor_mesh.mesh = pm
	floor_mesh.material_override = _mat(Color(0.85, 0.8, 0.7), 1.0)
	add_child(floor_mesh)
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.light_energy = 2.0
	sun.rotation_degrees = Vector3(-35, 20, 0)
	add_child(sun)
	_box(Vector3(0, 2.0, -6.0), Vector3(10, 4, 0.3), _mat(Color(0.85, 0.85, 0.85), 1.0))
	_box(Vector3(-4.9, 2.0, -2.0), Vector3(0.3, 4, 8), _mat(Color(0.8, 0.15, 0.1), 1.0))
	_box(Vector3(4.9, 2.0, -2.0), Vector3(0.3, 4, 8), _mat(Color(0.15, 0.7, 0.2), 1.0))
	_box(Vector3(0, 4.15, -3.5), Vector3(10, 0.3, 5), _mat(Color(0.8, 0.8, 0.8), 1.0))
	for p in [Vector3(-2.2, 1.5, -3.0), Vector3(-0.6, 1.5, -4.2), Vector3(1.2, 1.5, -2.4), Vector3(2.8, 1.5, -4.6)]:
		_box(p, Vector3(0.25, 3.0, 0.25), _mat(Color(0.9, 0.9, 0.9), 1.0))
	_box(Vector3(2.4, 0.6, -0.8), Vector3(1.2, 1.2, 1.2), _mat(Color(0.2, 0.3, 0.85), 1.0))
	_box(Vector3(-2.6, 0.4, 0.2), Vector3(0.8, 0.8, 0.8), _mat(Color(0.9, 0.75, 0.2), 1.0))
	_gi_camera(0)


func _ao_scene() -> void:
	# Contact detail for ambient occlusion: an overcast courtyard (no sun, a bright sky as the only light), so what the
	# camera sees is mostly ambient light and the occlusion is the picture. Creases where walls meet the floor and each
	# other, a step, and small things on the floor whose contact shadows are a few pixels wide: thin rods lying down
	# (2, 4 and 8 cm), pebbles, a sphere, a leaning plank and a stack of small boxes. A half size filter blurs exactly
	# these, so the ao check measures its error near them.
	var env := world_env.environment
	env.ssao_enabled = true
	env.ssao_intensity = ao_intensity
	env.ssil_enabled = false
	env.ssr_enabled = false
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.ambient_light_energy = 1.0
	var sky_mat: ProceduralSkyMaterial = env.sky.sky_material
	sky_mat.sky_top_color = Color(0.75, 0.78, 0.82)
	sky_mat.sky_horizon_color = Color(0.8, 0.8, 0.82)
	sky_mat.ground_horizon_color = Color(0.6, 0.6, 0.6)
	sky_mat.ground_bottom_color = Color(0.5, 0.5, 0.5)
	var floor_mesh := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(40, 40)
	floor_mesh.mesh = pm
	floor_mesh.material_override = _mat(Color(0.8, 0.8, 0.78), 1.0)
	add_child(floor_mesh)
	var light := _mat(Color(0.85, 0.85, 0.85), 1.0)
	_box(Vector3(0, 1.5, -5.0), Vector3(8, 3, 0.3), light)
	_box(Vector3(-4.0, 1.5, -2.5), Vector3(0.3, 3, 5), light)
	_box(Vector3(2.0, 0.15, -4.2), Vector3(3.0, 0.3, 1.3), light) # A step against the back wall.
	for k in 3: # Rods lying on the floor, 2, 4 and 8 cm thick.
		var w := 0.02 * pow(2.0, k)
		_box(Vector3(-1.5 + k * 0.9, w * 0.5, -1.5), Vector3(w, w, 2.0), light)
	for k in 12: # Pebbles.
		var size := 0.05 + 0.03 * float(k % 4)
		_box(Vector3(0.6 + float(k % 6) * 0.35, size * 0.5, -0.3 - float(k / 6) * 0.5), Vector3(size, size, size), light)
	var sphere := MeshInstance3D.new()
	var sm := SphereMesh.new()
	sm.radius = 0.35
	sm.height = 0.7
	sphere.mesh = sm
	sphere.material_override = light
	sphere.position = Vector3(-2.4, 0.35, -3.6)
	add_child(sphere)
	var plank := _box(Vector3(-3.6, 1.0, -4.2), Vector3(0.6, 2.4, 0.04), light) # Leaning into the corner.
	plank.rotation_degrees = Vector3(-18, 30, 0)
	_box(Vector3(3.0, 0.2, -2.0), Vector3(0.6, 0.4, 0.6), light) # A stack of small boxes.
	for k in 3:
		_box(Vector3(3.0 + k * 0.08, 0.5 + 0.2 * k, -2.0 - k * 0.05), Vector3(0.4 - k * 0.1, 0.2, 0.4 - k * 0.1), light)
	_gi_camera(0)


func _refl_scene() -> void:
	# Reflections' filter at half size: a glossy floor (roughness from --roughness), lit by a sun, reflecting coloured boxes,
	# thin posts and a sphere, whose reflections have sharp edges at low roughness and blurred ones higher up.
	world_env.environment.ssil_enabled = false
	var floor_mesh := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(40, 40)
	floor_mesh.mesh = pm
	floor_mesh.material_override = _mat(Color(0.3, 0.3, 0.32), floor_roughness, 0.8)
	if floor_roughness < 0.0:
		var m: StandardMaterial3D = floor_mesh.material_override
		m.roughness = 1.0
		m.roughness_texture = _roughness_gradient()
		m.uv1_scale = Vector3(5, 1, 1)
	add_child(floor_mesh)
	refl_floor = floor_mesh
	var sun := DirectionalLight3D.new()
	sun.shadow_enabled = true
	sun.light_energy = 1.5
	sun.rotation_degrees = Vector3(-40, 30, 0)
	add_child(sun)
	_box(Vector3(0, 2.0, -7.0), Vector3(10, 4, 0.3), _mat(Color(0.8, 0.8, 0.8), 0.9))
	_box(Vector3(-2.0, 0.6, -4.0), Vector3(1.2, 1.2, 1.2), _mat(Color(0.85, 0.1, 0.08), 0.6))
	_box(Vector3(2.2, 0.9, -4.5), Vector3(1.0, 1.8, 1.0), _mat(Color(0.1, 0.3, 0.9), 0.6))
	for k in 5:
		_box(Vector3(-3.0 + k * 1.4, 1.0, -2.5 - (k % 2) * 0.6), Vector3(0.08, 2.0, 0.08), _mat(Color(0.95, 0.85, 0.2), 0.5))
	var sphere := MeshInstance3D.new()
	var sm := SphereMesh.new()
	sm.radius = 0.5
	sm.height = 1.0
	sphere.mesh = sm
	sphere.material_override = _mat(Color(0.2, 0.8, 0.3), 0.4)
	sphere.position = Vector3(0.3, 0.5, -3.2)
	add_child(sphere)
	_gi_camera(0)


# Black to white along u: the gradient floor's roughness (read raw) and, in the rmap arm, its albedo (read as sRGB and
# written back out as sRGB by the linear tonemapper, so the pixel's grey is the roughness).
func _roughness_gradient() -> GradientTexture2D:
	var g := Gradient.new()
	g.set_color(0, Color(0, 0, 0))
	g.set_color(1, Color(1, 1, 1))
	var t := GradientTexture2D.new()
	t.gradient = g
	t.width = 1024
	t.height = 4
	return t


# The rmap arm: what each pixel's roughness is, for gi_metrics.py's --rmap.
func _show_roughness_map() -> void:
	var env := world_env.environment
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0, 0, 1)
	env.tonemap_mode = Environment.TONE_MAPPER_LINEAR
	env.ssr_enabled = false
	env.ssil_enabled = false
	env.ssao_enabled = false
	env.glow_enabled = false
	var red := StandardMaterial3D.new()
	red.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	red.albedo_color = Color(1, 0, 0)
	for child in get_children():
		if child is MeshInstance3D and child != refl_floor:
			child.material_override = red
	var m := StandardMaterial3D.new()
	m.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	if floor_roughness < 0.0:
		m.albedo_texture = _roughness_gradient()
		m.uv1_scale = Vector3(5, 1, 1)
	else:
		m.albedo_color = Color(floor_roughness, floor_roughness, floor_roughness)
	refl_floor.material_override = m


# The gi and ao cases' camera at frame p_t of its path: a sideways sway, forward and back, and a yaw, so every arm sees the
# same picture at the same frame and the motion uncovers surfaces behind the pillars every few frames. The ao case looks
# down more, at the floor and the things on it, from closer.
func _gi_camera(p_t: int) -> void:
	var t := float(p_t)
	if case_name == "refl":
		camera.position = Vector3(sin(t * 0.05) * 1.0, 1.2, 1.5 + cos(t * 0.035) * 0.5)
		camera.rotation_degrees = Vector3(-14.0, sin(t * 0.04) * 15.0, 0.0)
		return
	if case_name == "ao":
		camera.position = Vector3(sin(t * 0.05) * 1.0, 1.1, 1.0 + cos(t * 0.035) * 0.5)
		camera.rotation_degrees = Vector3(-26.0, sin(t * 0.04) * 15.0, 0.0)
		return
	camera.position = Vector3(sin(t * 0.05) * 1.5, 1.6, 3.0 + cos(t * 0.035) * 0.8)
	camera.rotation_degrees = Vector3(-8.0, sin(t * 0.04) * 20.0, 0.0)


func _apply_gi_arm(arm: String) -> void:
	var vp := get_viewport()
	for f in [Viewport.RAYTRACING_SHADOWS, Viewport.RAYTRACING_AMBIENT_OCCLUSION, Viewport.RAYTRACING_REFLECTIONS, Viewport.RAYTRACING_GLOBAL_ILLUMINATION]:
		vp.set_raytracing_quality(f, Viewport.RAYTRACING_QUALITY_OFF)
	var q: String = gi_arms[arm][0]
	_set_upscaler(gi_arms[arm][4])
	if q == "rmap":
		_show_roughness_map()
		return
	var feature: Viewport.RaytracingFeature = {"ao": Viewport.RAYTRACING_AMBIENT_OCCLUSION, "refl": Viewport.RAYTRACING_REFLECTIONS}.get(case_name, Viewport.RAYTRACING_GLOBAL_ILLUMINATION)
	if case_name == "ao":
		world_env.environment.ssao_enabled = q != "off"
	elif case_name == "refl":
		world_env.environment.ssr_enabled = q != "off"
	else:
		world_env.environment.ssil_enabled = q != "off"
	OS.set_environment({"ao": "GODOT_RT_TUNE_AO", "refl": "GODOT_RT_TUNE_REFLECTIONS"}.get(case_name, "GODOT_RT_TUNE_GI"), gi_arms[arm][1])
	OS.set_environment("GODOT_RT_SKIP", gi_arms[arm][2])
	if q != "off":
		vp.set_raytracing_quality(feature, {"low": Viewport.RAYTRACING_QUALITY_LOW, "medium": Viewport.RAYTRACING_QUALITY_MEDIUM, "high": Viewport.RAYTRACING_QUALITY_HIGH, "ultra": Viewport.RAYTRACING_QUALITY_ULTRA}[q])


func _save_raw(img: Image, path: String) -> void:
	img.convert(Image.FORMAT_RGB8)
	var f := FileAccess.open(path, FileAccess.WRITE)
	f.store_buffer(img.get_data())
	f.close()


# An arm's sixth field: "" native resolution, "dlss" DLSS Super Resolution (Quality), "rr" DLSS with Ray Reconstruction.
func _set_upscaler(p_mode: String) -> void:
	var vp := get_viewport()
	vp.scaling_3d_mode = Viewport.SCALING_3D_MODE_BILINEAR if p_mode == "" else Viewport.SCALING_3D_MODE_DLSS
	vp.dlss_quality = Viewport.DLSS_QUALITY_QUALITY
	vp.dlss_ray_reconstruction = p_mode == "rr"


# Each arm from no history: the still picture at the path's start after 120 frames, then the camera path frame by frame.
# Frames go out raw (RGB8, the viewport's size) for gi_metrics.py; the still also as a PNG.
func _gi_shots() -> void:
	var frames_dir := out_dir.path_join("%s_frames" % case_name)
	DirAccess.make_dir_recursive_absolute(frames_dir)
	var size := get_viewport().get_texture().get_size()
	print("GI_SIZE %d %d" % [size.x, size.y])
	for arm in arms:
		# A frame or two with the feature off throws the last arm's history away.
		get_viewport().set_raytracing_quality(Viewport.RAYTRACING_GLOBAL_ILLUMINATION, Viewport.RAYTRACING_QUALITY_OFF)
		get_viewport().set_raytracing_quality(Viewport.RAYTRACING_AMBIENT_OCCLUSION, Viewport.RAYTRACING_QUALITY_OFF)
		get_viewport().set_raytracing_quality(Viewport.RAYTRACING_REFLECTIONS, Viewport.RAYTRACING_QUALITY_OFF)
		_set_upscaler("")
		_gi_camera(0)
		for f in 3:
			await RenderingServer.frame_post_draw
		_apply_gi_arm(arm)
		var hold: int = gi_arms[arm][3]
		for f in (120 if hold <= 1 else 600):
			await RenderingServer.frame_post_draw
		var img := get_viewport().get_texture().get_image()
		img.save_png(out_dir.path_join("%s_%s.png" % [case_name, arm]))
		_save_raw(img, frames_dir.path_join("%s_still.raw" % arm))
		for k in extra_stills:
			await RenderingServer.frame_post_draw
			_save_raw(get_viewport().get_texture().get_image(), frames_dir.path_join("%s_still%02d.raw" % [arm, k]))
		for t in motion_frames:
			_gi_camera(t + 1)
			for h in hold:
				await RenderingServer.frame_post_draw
			_save_raw(get_viewport().get_texture().get_image(), frames_dir.path_join("%s_%03d.raw" % [arm, t]))
		print("GI_ARM %s" % arm)
	print("RT_DONE")
	get_tree().quit()


func _offscreen_floor() -> void:
	var floor_mesh := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(60, 60)
	floor_mesh.mesh = pm
	floor_mesh.material_override = _mat(Color(0.8, 0.8, 0.8), 0.03, 1.0)
	add_child(floor_mesh)
	floor_node = floor_mesh


func _screen_rect(points: Array) -> Rect2:
	var r := Rect2(camera.unproject_position(points[0]), Vector2.ZERO)
	for p in points:
		r = r.expand(camera.unproject_position(p))
	return r


func _apply_arm(arm: String) -> void:
	if case_name == "gi" or case_name == "ao" or case_name == "refl":
		_apply_gi_arm(arm)
		return
	var vp := get_viewport()
	for f in [Viewport.RAYTRACING_SHADOWS, Viewport.RAYTRACING_AMBIENT_OCCLUSION, Viewport.RAYTRACING_REFLECTIONS, Viewport.RAYTRACING_GLOBAL_ILLUMINATION]:
		vp.set_raytracing_quality(f, Viewport.RAYTRACING_QUALITY_OFF)
	if case_name == "visrange" or case_name == "noenv":
		vp.set_raytracing_quality(Viewport.RAYTRACING_SHADOWS, Viewport.RAYTRACING_QUALITY_HIGH)
		_apply_occluder_arm(arm)
	elif case_name == "particles":
		if arm != "raster":
			vp.set_raytracing_quality(Viewport.RAYTRACING_SHADOWS, Viewport.RAYTRACING_QUALITY_HIGH)
		particles.raytracing_enabled = arm == "on"
	elif case_name == "gishadow":
		vp.set_raytracing_quality(Viewport.RAYTRACING_GLOBAL_ILLUMINATION, quality)
		if features.has("reflections"):
			vp.set_raytracing_quality(Viewport.RAYTRACING_REFLECTIONS, quality)
		OS.set_environment("GODOT_RT_SKIP", "offscreen" if arm == "noshade" else "")
		OS.set_environment("GODOT_RT_HIT_SHADOWS", "full" if arm.begins_with("full") else arm)
	else:
		# "truth": what a perfect mirror would show, the camera mirrored under the floor with the floor hidden, raster only.
		floor_node.visible = arm != "truth"
		camera.position = Vector3(0, -1.5 if arm == "truth" else 1.5, 0)
		camera.rotation_degrees = Vector3(25 if arm == "truth" else -25, 0, 0)
		if arm == "truth":
			return
		if features.has("reflections"):
			vp.set_raytracing_quality(Viewport.RAYTRACING_REFLECTIONS, quality)
		if features.has("gi"):
			vp.set_raytracing_quality(Viewport.RAYTRACING_GLOBAL_ILLUMINATION, quality)
		# The control of each case: what it changes, switched off.
		var control: String = {"offscreen": "offscreen", "foliage": "alpharays", "night": "positional", "nightspec": "specular", "sunspec": "specular", "hittex": "hitdetail"}[case_name] if control_override.is_empty() else control_override
		OS.set_environment("GODOT_RT_SKIP", control if arm == "off" else "")


# Mean luminance of the patch (particles), how red the lower half is (offscreen and night: red minus the mean of green and
# blue), how green the plant's reflection is (foliage: green minus the mean of red and blue), how white (nightspec and
# sunspec: the least of green and blue, which a red surface only has in its highlight), how much the picture changes from
# one pixel to the one 8 to the right (hittex: luminance, the checker's squares), or the mean absolute difference from the
# "full" arm's picture (gishadow).
func _metric(img: Image) -> float:
	var r := Rect2i(metric_rect).intersection(Rect2i(0, 0, img.get_width(), img.get_height()))
	var sum := 0.0
	var n := 0
	for y in range(r.position.y, r.end.y, 4):
		for x in range(r.position.x, r.end.x, 4):
			var c := img.get_pixel(x, y)
			match case_name:
				"particles", "visrange", "noenv":
					sum += c.get_luminance()
				"foliage":
					sum += c.g - 0.5 * (c.r + c.b)
				"nightspec", "sunspec":
					sum += min(c.g, c.b)
				"hittex":
					sum += abs(c.get_luminance() - img.get_pixel(min(x + 8, img.get_width() - 1), y).get_luminance())
				"gishadow":
					var f := full_image.get_pixel(x, y)
					sum += (abs(c.r - f.r) + abs(c.g - f.g) + abs(c.b - f.b)) / 3.0
				_:
					sum += c.r - 0.5 * (c.g + c.b)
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
		if arm == "full":
			full_image = img
		img.save_png(out_dir.path_join("%s_%s.png" % [case_name, arm]))
		print("METRIC %s %s %.5f rect=%s" % [case_name, arm, _metric(img), str(metric_rect)])
	print("RT_DONE")
	get_tree().quit()


# GPU milliseconds of the frame's ray traced passes, from the renderer's own timestamps (each "Ray Traced ..." mark to the
# next mark), or -1 when the frame has none. r_parts gets each mark's own time by its name.
func _rt_pass_ms(rd: RenderingDevice, r_parts := {}) -> float:
	var n := rd.get_captured_timestamps_count()
	var total := 0.0
	var found := false
	for k in range(0, n - 1):
		var name := rd.get_captured_timestamp_name(k)
		if name.begins_with("Ray Traced"):
			var ms := (rd.get_captured_timestamp_gpu_time(k + 1) - rd.get_captured_timestamp_gpu_time(k)) / 1000000.0
			total += ms
			r_parts[name] = r_parts.get(name, 0.0) + ms
			found = true
	return total if found else -1.0


func _bench() -> void:
	var vp_rid := get_viewport().get_viewport_rid()
	var rd := RenderingServer.get_rendering_device()
	for round in rounds:
		for arm in arms:
			_apply_arm(arm)
			var sum := 0.0
			var n := 0
			var pass_sum := 0.0
			var pass_n := 0
			var parts := {}
			for f in block:
				await RenderingServer.frame_post_draw
				if f >= block / 4:
					sum += RenderingServer.viewport_get_measured_render_time_gpu(vp_rid)
					n += 1
					var frame_parts := {}
					var pass_ms := _rt_pass_ms(rd, frame_parts)
					if pass_ms >= 0.0:
						pass_sum += pass_ms
						pass_n += 1
						for k in frame_parts:
							parts[k] = parts.get(k, 0.0) + frame_parts[k]
			var part_text := ""
			for k in parts:
				part_text += " %s=%.4f" % [String(k).replace("Ray Traced ", "").replace(" ", "_"), parts[k] / max(pass_n, 1)]
			print("BENCH %s count=%d round=%d arm=%s gpu_ms=%.4f rt_pass_ms=%.4f%s" % [case_name, count, round, arm, sum / n, pass_sum / max(pass_n, 1), part_text])
	print("RT_DONE")
	get_tree().quit()
