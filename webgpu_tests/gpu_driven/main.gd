extends Node3D
# Args after "--": gd=0|1 (GPU-driven rendering)  side=105 (grid side, side*side buildings)  mm=50000 (multimesh instances in total)
# shadows=0|1  view=street|aerial|fly  frames=300  shot=path  omni=0|1 (a few shadowed omni lights)  seed=7
# fly: speed=5 (metres a frame, 60 fps: 300 m/s; without it the flight is 1.2 a frame and loops)  wall=1 (a wall across the
# street the flight passes through)  seq=dir (a PNG of each of the next seqn=90 frames)
# props=4 (small separate nodes inside each building)  blocks=1 (a town of terraces, nearly touching)  sun=50 (the sun's height in degrees)  shield=1 (a deck over the middle of the town that hides the buildings under it from the sun)
# view=lap: a lap around the edge of the town at speed=S metres a frame, looking in (the town: side=24 mm=0 is 441 separate
# MeshInstance3D casters under a sun with four cascades)

var args := {}
var camera: Camera3D
var frames_target := 300
var frame := 0
var warm := 90
var wall_ms := 0.0
var draws := 0
var objects := 0
var prims := 0
var last_t := 0
var cpu_samples := PackedFloat64Array()
var gpu_samples := PackedFloat64Array()
var view := "street"
var side := 105
const SPACING := 6.0

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.split("=")
		if kv.size() == 2:
			args[kv[0]] = kv[1]
	DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
	# render=WxH: draw the 3D at that size into a smaller window (VIEWPORT scaling). On Xvfb a full-size window measures the
	# copy to Xvfb, not the GPU, which then idles at its lowest clock (TASKS.md 3 trap 126).
	if args.has("render"):
		var wh: PackedStringArray = args["render"].split("x")
		get_tree().root.content_scale_mode = Window.CONTENT_SCALE_MODE_VIEWPORT
		get_tree().root.content_scale_size = Vector2i(int(wh[0]), int(wh[1]))
	side = int(args.get("side", "105"))
	view = args.get("view", "street")
	frames_target = int(args.get("frames", "300"))
	var shadows: bool = args.get("shadows", "1") == "1"
	var rng := RandomNumberGenerator.new()
	rng.seed = int(args.get("seed", "7"))

	# Eight meshes of different cost and eight materials.
	var meshes: Array[Mesh] = []
	var box := BoxMesh.new()
	meshes.append(box)
	var cyl := CylinderMesh.new()
	cyl.radial_segments = 24
	meshes.append(cyl)
	var cap := CapsuleMesh.new()
	meshes.append(cap)
	var pri := PrismMesh.new()
	meshes.append(pri)
	var tor := TorusMesh.new()
	tor.rings = 24
	tor.ring_segments = 12
	meshes.append(tor)
	var sph := SphereMesh.new()
	sph.radial_segments = 32
	sph.rings = 16
	meshes.append(sph)
	var big := SphereMesh.new()
	big.radial_segments = 96
	big.rings = 48
	meshes.append(big)
	var box2 := BoxMesh.new()
	box2.subdivide_width = 8
	box2.subdivide_height = 8
	box2.subdivide_depth = 8
	meshes.append(box2)
	var mats: Array[Material] = []
	var mat_count := int(args.get("mats", "8"))
	for i in mat_count:
		var m := StandardMaterial3D.new()
		m.albedo_color = Color.from_hsv(rng.randf(), rng.randf_range(0.1, 0.5), rng.randf_range(0.5, 0.95))
		m.roughness = rng.randf_range(0.3, 0.9)
		m.metallic = 0.0 if i % 3 else 0.5
		mats.append(m)

	var city := Node3D.new()
	city.name = "City"
	add_child(city)
	var mm_city: bool = args.get("mm_city", "0") == "1"
	var groups := {}
	for ix in side:
		for iz in side:
			# Streets: leave every 7th row/column empty so the camera can see down them.
			if ix % 7 == 3 or iz % 7 == 3:
				continue
			var k := rng.randi() % 8
			var mat_i := (k * 3 + rng.randi() % 3) % 8 if mat_count <= 8 else rng.randi() % mat_count
			var h := rng.randf_range(3.0, 30.0) if rng.randf() < 0.5 else rng.randf_range(1.0, 8.0)
			var w := rng.randf_range(2.0, 4.2)
			var turn := rng.randf() * TAU
			if args.get("blocks", "0") == "1":
				# Terraces: squarely placed blocks that nearly touch, so that a building stands behind the ones in front of it.
				w = rng.randf_range(5.2, 5.8)
				turn = 0.0
			var xf := Transform3D(Basis(Vector3.UP, turn).scaled(Vector3(w, h, w)), Vector3((ix - side * 0.5) * SPACING, h * 0.5, (iz - side * 0.5) * SPACING))
			if mm_city:
				var key := k * 1000 + mat_i
				if not groups.has(key):
					groups[key] = []
				groups[key].append(xf)
				continue
			var mi := MeshInstance3D.new()
			mi.mesh = meshes[k]
			mi.material_override = mats[mat_i]
			mi.transform = xf
			mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON if shadows else GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			city.add_child(mi)
			# What a house holds: small separate nodes inside it, which the sun never reaches past its walls and roof.
			for p in int(args.get("props", "0")):
				var prop := MeshInstance3D.new()
				prop.mesh = meshes[(k + p + 1) % 8]
				prop.material_override = mats[(mat_i + p) % mat_count]
				var inside := Vector3(rng.randf_range(-0.3, 0.3), rng.randf_range(-0.4, 0.2), rng.randf_range(-0.3, 0.3)) * Vector3(w, h, w)
				prop.transform = Transform3D(Basis(Vector3.UP, rng.randf() * TAU).scaled(Vector3.ONE * 0.9), xf.origin + inside)
				prop.cast_shadow = mi.cast_shadow
				city.add_child(prop)

	for key in groups:
		var gm := MultiMesh.new()
		gm.transform_format = MultiMesh.TRANSFORM_3D
		gm.mesh = meshes[key / 1000]
		gm.instance_count = groups[key].size()
		for i in gm.instance_count:
			gm.set_instance_transform(i, groups[key][i])
		var gmi := MultiMeshInstance3D.new()
		gmi.multimesh = gm
		gmi.material_override = mats[key % 1000]
		gmi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON if shadows else GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		city.add_child(gmi)

	# MultiMesh: scattered props (trees) over the whole city, 4 patches.
	var mm_total := int(args.get("mm", "50000"))
	var tree_mesh := CylinderMesh.new()
	tree_mesh.top_radius = 0.0
	tree_mesh.bottom_radius = 0.6
	tree_mesh.height = 3.0
	tree_mesh.radial_segments = 12
	tree_mesh.material = mats[1]
	for p in (4 if mm_total > 0 else 0):
		var mm := MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.mesh = tree_mesh
		mm.instance_count = mm_total / 4
		var half := side * SPACING * 0.5
		for i in mm.instance_count:
			var pos := Vector3(rng.randf_range(-half, half), 1.5, rng.randf_range(-half, half))
			mm.set_instance_transform(i, Transform3D(Basis(Vector3.UP, rng.randf() * TAU).scaled(Vector3.ONE * rng.randf_range(0.6, 1.6)), pos))
		var mmi := MultiMeshInstance3D.new()
		mmi.multimesh = mm
		mmi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON if shadows else GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		add_child(mmi)

	if args.get("wall", "0") == "1":
		# A wall across the street, which a flight at speed=S passes through 45 frames after the warm-up.
		var wall := MeshInstance3D.new()
		var wall_mesh := BoxMesh.new()
		wall_mesh.size = Vector3(14.0, 40.0, 1.0)
		wall.mesh = wall_mesh
		wall.material_override = mats[2]
		wall.position = Vector3((3 - side * 0.5) * SPACING, 20.0, side * SPACING * 0.5 - 20.0 - 45.0 * float(args.get("speed", "1.2")))
		add_child(wall)

	if args.get("shield", "0") == "1":
		# A deck over the middle of the town (a flyover, a roof): along the sun's rays it covers what is under it, so the shadow
		# maps hold it in front of those buildings, and their own draws change nothing in them.
		var shield := MeshInstance3D.new()
		var shield_mesh := BoxMesh.new()
		shield_mesh.size = Vector3(side * SPACING * 0.7, 2.0, side * SPACING * 0.7)
		shield.mesh = shield_mesh
		shield.material_override = mats[2]
		shield.position = Vector3(0.0, 40.0, 0.0)
		add_child(shield)

	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(side * SPACING * 1.4, side * SPACING * 1.4)
	ground.mesh = plane
	ground.material_override = mats[5]
	add_child(ground)

	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-float(args.get("sun", "50")), 30, 0)
	light.shadow_enabled = shadows
	light.directional_shadow_max_distance = 300.0
	add_child(light)
	if args.get("omni", "0") == "1":
		for i in 4:
			var o := OmniLight3D.new()
			o.omni_range = 60
			o.shadow_enabled = true
			o.position = Vector3(-30 + i * 20, 12, -20)
			add_child(o)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.45, 0.55, 0.7)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.5, 0.55, 0.6)
	add_child(env)

	camera = Camera3D.new()
	camera.far = 1500
	camera.fov = 90
	add_child(camera)
	_place_camera(0)

	var vp := get_viewport()
	vp.set("gpu_driven_enabled", args.get("gd", "0") == "1")
	if args.has("quality"):
		vp.set("gpu_driven_quality", int(args["quality"]))
	RenderingServer.viewport_set_measure_render_time(vp.get_viewport_rid(), true)
	print("gpu driven supported: ", RenderingServer.call("is_gpu_driven_supported") if RenderingServer.has_method("is_gpu_driven_supported") else "n/a (no API)")
	print("scene: ", city.get_child_count(), " mesh instances, ", mm_total, " multimesh instances, view=", view, " shadows=", shadows)

func _place_camera(f: int) -> void:
	match view:
		"street":
			# In a street (column 3 mod 7), looking down it, slowly walking.
			var x := (3 - side * 0.5) * SPACING
			camera.position = Vector3(x, 2.0, -side * SPACING * 0.5 + 20.0 + fmod(f * 0.05, 100.0))
			camera.rotation_degrees = Vector3(-2, 0, 0)
			camera.rotation.y = PI + sin(f * 0.01) * 0.15
		"aerial":
			camera.position = Vector3(0, 110, side * SPACING * 0.5 * 0.8)
			camera.rotation_degrees = Vector3(-35, 0, 0)
		"fly":
			# Down a street at 72 m/s, a little over the low roofs, weaving a bit (never through a wall).
			var t := f * 0.02
			var x := (3 - side * 0.5) * SPACING + sin(t * 0.7) * 2.0
			var travelled := fmod(f * 1.2, side * SPACING - 60.0)
			if args.has("speed"):
				travelled = maxf(f - warm, 0.0) * float(args["speed"])
			camera.position = Vector3(x, 8.0 + sin(t * 0.5) * 2.0, side * SPACING * 0.5 - 20.0 - travelled)
			camera.rotation_degrees = Vector3(-3, sin(t) * 6.0, 0)

func _process(_d: float) -> void:
	var now := Time.get_ticks_usec()
	frame += 1
	_place_camera(frame)
	var rid := get_viewport().get_viewport_rid()
	if frame > warm:
		var c := RenderingServer.viewport_get_measured_render_time_cpu(rid) + RenderingServer.get_frame_setup_time_cpu()
		var g := RenderingServer.viewport_get_measured_render_time_gpu(rid)
		cpu_samples.append(c)
		gpu_samples.append(g)
		draws += RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_DRAW_CALLS_IN_FRAME)
		objects += RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_OBJECTS_IN_FRAME)
		prims += RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME)
		wall_ms += (now - last_t) / 1000.0
	last_t = now
	if args.has("seq") and frame > warm and frame <= warm + int(args.get("seqn", "90")):
		get_viewport().get_texture().get_image().save_png("%s/f%04d.png" % [args["seq"], frame - warm])
	if args.has("shot") and frame == warm + 5:
		get_viewport().get_texture().get_image().save_png(args["shot"])
		print("saved ", args["shot"])
	if frame >= warm + frames_target:
		cpu_samples.sort()
		gpu_samples.sort()
		var n := float(frames_target)
		print("RESULT gd=%s view=%s shadows=%s cpu_ms_med=%.3f cpu_ms_mean=%.3f gpu_ms_med=%.3f gpu_ms_mean=%.3f cpu_ms_p10=%.3f gpu_ms_p10=%.3f draws=%d objects=%d prims=%d wall_ms=%.2f" % [
			args.get("gd", "0"), view, args.get("shadows", "1"), cpu_samples[cpu_samples.size() / 2], _mean(cpu_samples), gpu_samples[gpu_samples.size() / 2], _mean(gpu_samples), cpu_samples[cpu_samples.size() / 10], gpu_samples[gpu_samples.size() / 10],
			draws / frames_target, objects / frames_target, prims / frames_target, wall_ms / n])
		get_tree().quit()

func _mean(a: PackedFloat64Array) -> float:
	var s := 0.0
	for v in a:
		s += v
	return s / a.size()
