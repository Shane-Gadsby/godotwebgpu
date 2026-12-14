extends Node3D
# Args after "--": mesh=rock (the file name in user://)  spacing=3 (between rocks)  flight=0 (a fast fly-over at this many metres a second from frame 60; every=6 saves each 6th frame to seq=dir)  mode=normal|vg|clusters|levels|pages  n=20 (grid side)  frames=300  shot=path  detail=400  thr=1.0  thrs=1.0 (shadow map texels)  shadows=0|1  light=dir|omni|spot  probe=1  closeup=1  taa=1  fsr2=1  spin=1 (rocks turn)  debug=motion  animate=1  budget=FRAME:MB  rate=FRAME:MB (the streaming runtime API) (nudge the light so a positional shadow map renders every frame)

var args := {}
var MESH_PATH := "user://rock.res"

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.split("=")
		if kv.size() == 2:
			args[kv[0]] = kv[1]
	MESH_PATH = "user://%s.res" % args.get("mesh", "rock")
	var mode: String = args.get("mode", "vg")
	var side: int = int(args.get("n", "20"))
	var detail: int = int(args.get("detail", "400"))
	var spacing: float = float(args.get("spacing", "3"))
	DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
	if args.get("small", "0") == "1":
		# Trap 126: the 3D at 1920 x 1080 shown in a quarter-size window, so Xvfb's copy does not set the GPU's clock.
		get_tree().root.content_scale_mode = Window.CONTENT_SCALE_MODE_VIEWPORT
		get_tree().root.content_scale_size = Vector2i(1920, 1080)
		get_window().size = Vector2i(480, 270)
	print("virtual geometry supported: ", RenderingServer.is_virtual_geometry_supported())

	var mesh: ArrayMesh
	if ResourceLoader.exists(MESH_PATH) and args.get("rebuild", "0") == "0":
		mesh = load(MESH_PATH)
		# The load peak: the most system memory the process held up to here, and what it holds once the mesh is loaded.
		print("LOADMEM static_mb=%.2f peak_mb=%.2f" % [OS.get_static_memory_usage() / 1048576.0, OS.get_static_memory_peak_usage() / 1048576.0])
		if args.get("info", "1") == "1":
			print("loaded mesh from disk, has VG: ", mesh.surface_has_virtual_geometry(0))
	else:
		mesh = build_rock(detail)
		var t0 := Time.get_ticks_msec()
		var err := mesh.generate_virtual_geometry()
		print("generate_virtual_geometry: ", err, " in ", Time.get_ticks_msec() - t0, " ms")
		if args.get("pages", "0") != "0":
			# The pages, their vertices and the arrays go to a file the saved mesh names (rendering/virtual_geometry/page_files).
			# pages=ext also saves the mesh without them: it then needs its file.
			print("save_virtual_geometry_pages: ", mesh.save_virtual_geometry_pages("user://%s.vgpages" % args.get("mesh", "rock"), args.get("pages", "0") == "ext"))
		ResourceSaver.save(mesh, MESH_PATH)
	if args.get("info", "1") == "1":
		# Reads the data whole (out of the page file when there is one), which a memory measurement does not want.
		print("VG info: ", mesh.surface_get_virtual_geometry_info(0))

	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.75, 0.62, 0.5)
	mat.roughness = 0.6
	print("mesh surfaces: ", mesh.get_surface_count()) # 0 when a mesh saved without its arrays cannot find its page file.
	if mesh.get_surface_count() > 0:
		mesh.surface_set_material(0, mat)

	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	for ix in side:
		for iz in side:
			var mi := MeshInstance3D.new()
			mi.mesh = mesh
			mi.transform = Transform3D(Basis(Vector3.UP, rng.randf() * TAU).scaled(Vector3.ONE * rng.randf_range(0.8, 1.2)), Vector3((ix - side * 0.5) * spacing, 0.0, -iz * spacing))
			mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON if args.get("shadows", "0") == "1" else GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			add_child(mi)
			rocks.append(mi)

	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(400 + side * spacing, 400 + side * spacing)
	ground.mesh = plane
	ground.position = Vector3(0, -1.1, -side * spacing * 0.5)
	add_child(ground)

	var shadows: bool = args.get("shadows", "0") == "1"
	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-50, 30, 0)
	light.shadow_enabled = shadows and args.get("light", "dir") == "dir"
	add_child(light)
	# light=omni or light=spot: a positional light over the field, with the shadows on it instead of the sun's.
	if args.get("light", "dir") == "omni":
		var omni := OmniLight3D.new()
		omni.position = Vector3(0, 7, -side * 1.5)
		omni.omni_range = side * 2.5
		omni.light_energy = 6.0
		omni.shadow_enabled = shadows
		add_child(omni)
		moving_light = omni
	elif args.get("light", "dir") == "spot":
		var spot := SpotLight3D.new()
		spot.position = Vector3(0, 14, -side * 1.5 + 4)
		spot.rotation_degrees = Vector3(-90, 0, 0)
		spot.spot_range = 40.0
		spot.spot_angle = 55.0
		spot.light_energy = 12.0
		spot.shadow_enabled = shadows
		add_child(spot)
		moving_light = spot
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.45, 0.55, 0.7)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.5, 0.55, 0.6)
	add_child(env)

	if args.get("probe", "0") == "1":
		# A reflection probe that renders every frame, and a mirror ball showing what it sees (the rocks, drawn by the probe).
		var probe := ReflectionProbe.new()
		probe.update_mode = ReflectionProbe.UPDATE_ALWAYS
		probe.size = Vector3(80, 30, 80)
		probe.position = Vector3(0, 4, -side * 1.5)
		add_child(probe)
		var ball := MeshInstance3D.new()
		var sph := SphereMesh.new()
		ball.mesh = sph
		var bm := StandardMaterial3D.new()
		bm.metallic = 1.0
		bm.roughness = 0.05
		ball.material_override = bm
		ball.position = Vector3(1.2, 0.2, 3.0)
		add_child(ball)

	var cam := Camera3D.new()
	cam.position = Vector3(0, 6, 8)
	cam.rotation_degrees = Vector3(-14, 0, 0)
	if args.get("closeup", "0") == "1":
		# Close to the first rocks, so the shadows on the ground show their detail.
		cam.position = Vector3(-1.0, 2.6, 4.5)
		cam.rotation_degrees = Vector3(-22, 6, 0)
	cam.far = 2000
	add_child(cam)
	camera = cam

	var vp := get_viewport()
	vp.virtual_geometry_error_threshold = float(args.get("thr", "1.0"))
	vp.virtual_geometry_shadow_error_threshold = float(args.get("thrs", "1.0"))
	vp.virtual_geometry_enabled = mode != "normal"
	# taa=1 with spin=1: moving surfaces go through the motion pass; debug=motion shows the motion vectors.
	vp.use_taa = args.get("taa", "0") == "1"
	if args.get("fsr2", "0") == "1":
		# FSR 2 (like DLSS) draws the moving surfaces in a motion pass of their own.
		vp.scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR2
		vp.scaling_3d_scale = 0.77
	if args.get("debug", "") == "motion":
		vp.debug_draw = Viewport.DEBUG_DRAW_MOTION_VECTORS
	match mode:
		"clusters": vp.debug_draw = Viewport.DEBUG_DRAW_VIRTUAL_GEOMETRY_CLUSTERS
		"levels": vp.debug_draw = Viewport.DEBUG_DRAW_VIRTUAL_GEOMETRY_LEVELS
		"pages": vp.debug_draw = Viewport.DEBUG_DRAW_VIRTUAL_GEOMETRY_PAGES
	RenderingServer.viewport_set_measure_render_time(vp.get_viewport_rid(), true)
	frames_target = int(args.get("frames", "300"))

var camera: Camera3D
# Positional lights draw their shadow maps again only when something changed, so a measurement nudges the light each frame (animate=1).
var moving_light: Light3D
var rocks: Array[MeshInstance3D] = []
var frames_target := 300
var frame := 0
var cpu_ms := 0.0
var gpu_ms := 0.0
var prims := 0
var last_t := 0

func _process(_d: float) -> void:
	var now := Time.get_ticks_usec()
	frame += 1
	if args.get("spin", "0") == "1":
		for r in rocks:
			r.rotate_y(0.02)
	if args.get("animate", "0") == "1" and moving_light:
		moving_light.position.x += sin(frame * 0.5) * 0.02
	if float(args.get("flight", "0")) > 0.0 and camera and frame >= 60:
		# A deterministic fly-over: the camera is a function of the frame number, so two runs see the same views.
		var t := float(frame - 60) / 60.0
		var speed := float(args.get("flight", "0"))
		camera.position = Vector3(sin(t * 0.7) * 14.0, 2.2 + sin(t * 1.3) * 1.2, 8.0 - speed * t)
		camera.rotation_degrees = Vector3(-6.0 + sin(t * 1.1) * 4.0, -sin(t * 0.7) * 8.0, 0.0)
	if args.get("move", "0") == "1" and camera:
		camera.position = Vector3(sin(frame * 0.04) * 9.0, 6.0, 8.0)
		camera.rotation_degrees = Vector3(-14, -sin(frame * 0.04) * 12.0, 0)
	if frame > 60:
		cpu_ms += (now - last_t) / 1000.0
		gpu_ms += RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid())
		prims += RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME)
	last_t = now
	if args.has("seq") and frame >= 60 and frame < 60 + int(args.get("seqn", "120")) and (frame - 60) % int(args.get("every", "1")) == 0:
		get_viewport().get_texture().get_image().save_png("%s/f%04d.png" % [args["seq"], frame - 60])
	if args.has("shot") and frame == 70:
		var img := get_viewport().get_texture().get_image()
		img.save_png(args["shot"])
		print("saved ", args["shot"])
	# budget=FRAME:MB and rate=FRAME:MB change the streaming budget and upload rate through the runtime API at that frame.
	for key in ["budget", "rate"]:
		if args.has(key):
			var parts: PackedStringArray = String(args[key]).split(":")
			if parts.size() == 2 and frame == int(parts[0]):
				var before: Dictionary = RenderingServer.virtual_geometry_get_streaming_info()
				if key == "budget":
					RenderingServer.virtual_geometry_set_streaming_budget(float(parts[1]))
				else:
					RenderingServer.virtual_geometry_set_streaming_upload_rate(float(parts[1]))
				print("VGAPI frame=%d %s=%s budget=%.3f rate=%.3f pool_mb_before=%.3f" % [frame, key, parts[1], RenderingServer.virtual_geometry_get_streaming_budget(), RenderingServer.virtual_geometry_get_streaming_upload_rate(), before.get("pool_bytes", 0) / 1048576.0])
	if args.has("budget") and frame == int(String(args["budget"]).split(":")[0]) + 2:
		# Two frames on: the shrink happens at the start of the next frame's streaming step.
		print("VGAPI after pool_mb=%.3f" % [RenderingServer.virtual_geometry_get_streaming_info().get("pool_bytes", 0) / 1048576.0])
	if frame >= 60 + frames_target:
		var n := float(frames_target)
		print("RESULT mode=%s n=%s frame_ms=%.3f gpu_ms=%.3f primitives_reported=%d" % [args.get("mode", "vg"), args.get("n", "20"), cpu_ms / n, gpu_ms / n, prims / frames_target])
		# Memory at the end: the renderer's buffers and all video memory, and what the streaming holds.
		var info: Dictionary = RenderingServer.virtual_geometry_get_streaming_info()
		print("VGMEM buffer_mb=%.2f video_mb=%.2f pool_mb=%.3f vertex_pool_mb=%.3f budget_mb=%.3f rate_mb=%.3f resident=%d total=%d no_buffers=%d saved_mb=%.2f static_mb=%.2f peak_mb=%.2f disk_reads=%d disk_mb=%.2f cache_mb=%.2f disk_failures=%d vtx_used=%d vtx_cap=%d words_used=%d words_cap=%d compactions=%d" % [
			RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_BUFFER_MEM_USED) / 1048576.0,
			RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_VIDEO_MEM_USED) / 1048576.0,
			info.get("pool_bytes", 0) / 1048576.0, info.get("vertex_pool_bytes", 0) / 1048576.0,
			info.get("budget_bytes", 0) / 1048576.0, info.get("upload_bytes_per_frame", 0) / 1048576.0,
			info.get("resident_pages", 0), info.get("total_pages", 0),
			info.get("surfaces_without_buffers", 0), info.get("surface_buffer_bytes_saved", 0) / 1048576.0,
			OS.get_static_memory_usage() / 1048576.0, OS.get_static_memory_peak_usage() / 1048576.0,
			info.get("disk_reads", 0), info.get("disk_bytes", 0) / 1048576.0, info.get("cache_bytes", 0) / 1048576.0, info.get("disk_failures", 0),
			info.get("vertices_used", 0), info.get("vertex_capacity", 0),
			info.get("words_used", 0), info.get("word_capacity", 0), info.get("compactions", 0)])
		get_tree().quit()

func build_rock(detail: int) -> ArrayMesh:
	var sphere := SphereMesh.new()
	sphere.radial_segments = detail * 2
	sphere.rings = detail
	var arrays := sphere.get_mesh_arrays()
	var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var noise := FastNoiseLite.new()
	noise.frequency = 0.9
	noise.fractal_octaves = 6
	var out := PackedVector3Array()
	out.resize(verts.size())
	for i in verts.size():
		var d := verts[i].normalized()
		out[i] = d * (1.0 + 0.18 * noise.get_noise_3dv(d * 2.0) + 0.02 * noise.get_noise_3dv(d * 11.0))
	arrays[Mesh.ARRAY_VERTEX] = out
	# Normals from the displaced surface.
	var st := SurfaceTool.new()
	st.create_from_arrays(arrays)
	st.generate_normals()
	var mesh := st.commit()
	print("rock: ", mesh.surface_get_array_len(0), " vertices, ", mesh.surface_get_array_index_len(0) / 3, " triangles")
	return mesh
