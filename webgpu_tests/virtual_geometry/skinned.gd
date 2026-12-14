extends Node3D
# A crowd of skinned characters (TASKS.md 2.72, board task 138). Args after "--":
#   mode=normal|vg|clusters|levels   n=10 (grid side)   spacing=1.6   detail=120 (rings of each body; twice that round it)   frames=130
#   novg=1 (no cluster data on the mesh at all: what a skinned surface was before the task)   shapes=1 (a blend shape, weighted over time)
#   anim=0|1 (the poses change every frame; 1 by default)   freeze=F (the poses stop at frame F, so a picture is a function of the pose)
#   shot=path (frame 70)   seq=dir seqn=60 every=1 (frames from 60 on)   thr=1.0  thrs=1.0 (shadow map texels)  shadows=0|1  taa=1  fsr2=1  bones=5
#   shift=40 (every pose moves the whole body this far along x, away from its bind pose, and the camera follows: the bind pose is off screen)
#   still=1 (no skeleton: the mesh is drawn in its bind pose, so it needs no skinning: the cost of the raster alone)
# Every pose is a function of the frame number, so two runs see the same picture.

var args := {}
var frames_target := 130
var frame := 0
var skeletons: Array[Skeleton3D] = []
var meshinstances: Array[MeshInstance3D] = []
var bone_count := 5
var use_shapes := false
var shift := 0.0
var cpu_ms := 0.0
var gpu_ms := 0.0
var prims := 0
var last_t := 0

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.split("=")
		if kv.size() == 2:
			args[kv[0]] = kv[1]
	var mode: String = args.get("mode", "vg")
	var side: int = int(args.get("n", "10"))
	var detail: int = int(args.get("detail", "120"))
	var spacing: float = float(args.get("spacing", "1.6"))
	bone_count = int(args.get("bones", "5"))
	use_shapes = args.get("shapes", "0") == "1"
	shift = float(args.get("shift", "0"))
	DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
	if args.get("small", "0") == "1":
		# Trap 126: the 3D at 1920 x 1080 shown in a quarter-size window, so Xvfb's copy does not set the GPU's clock.
		get_tree().root.content_scale_mode = Window.CONTENT_SCALE_MODE_VIEWPORT
		get_tree().root.content_scale_size = Vector2i(1920, 1080)
		get_window().size = Vector2i(480, 270)
	print("virtual geometry supported: ", RenderingServer.is_virtual_geometry_supported())

	var mesh := build_body(detail)
	if args.get("novg", "0") != "1":
		var t0 := Time.get_ticks_msec()
		var err := mesh.generate_virtual_geometry()
		print("generate_virtual_geometry: ", err, " in ", Time.get_ticks_msec() - t0, " ms; has VG: ", mesh.surface_has_virtual_geometry(0))
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.72, 0.6, 0.52)
	mat.roughness = 0.55
	mesh.surface_set_material(0, mat)

	var skin := Skin.new()
	for b in bone_count:
		skin.add_bind(b, Transform3D(Basis(), Vector3(0, -(_rest_y(b)), 0)))

	var rng := RandomNumberGenerator.new()
	rng.seed = 11
	var shadows: bool = args.get("shadows", "0") == "1"
	for ix in side:
		for iz in side:
			var holder := Node3D.new()
			holder.transform = Transform3D(Basis(Vector3.UP, rng.randf() * TAU), Vector3((ix - side * 0.5) * spacing, 1.1, -iz * spacing))
			add_child(holder)
			var mi := MeshInstance3D.new()
			mi.mesh = mesh
			mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON if shadows else GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			if args.get("still", "0") == "1":
				holder.add_child(mi)
			else:
				var sk := Skeleton3D.new()
				for b in bone_count:
					sk.add_bone("b%d" % b)
					if b > 0:
						sk.set_bone_parent(b, b - 1)
					var rest_local := Vector3(0, _rest_y(b) - (_rest_y(b - 1) if b > 0 else 0.0), 0)
					sk.set_bone_rest(b, Transform3D(Basis(), rest_local))
					sk.set_bone_pose_position(b, rest_local)
				holder.add_child(sk)
				sk.add_child(mi)
				mi.skin = skin
				mi.skeleton = NodePath("..")
				skeletons.append(sk)
			meshinstances.append(mi)

	var ground := MeshInstance3D.new()
	var plane := PlaneMesh.new()
	plane.size = Vector2(60 + side * spacing + absf(shift) * 2.0, 60 + side * spacing)
	ground.mesh = plane
	ground.position = Vector3(shift, 0, -side * spacing * 0.5)
	add_child(ground)

	var light := DirectionalLight3D.new()
	light.rotation_degrees = Vector3(-50, 30, 0)
	light.shadow_enabled = shadows
	add_child(light)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.45, 0.55, 0.7)
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.5, 0.55, 0.6)
	add_child(env)

	var cam := Camera3D.new()
	cam.position = Vector3(shift, 2.4, 4.2)
	cam.rotation_degrees = Vector3(-10, 0, 0)
	cam.far = 500
	add_child(cam)

	var vp := get_viewport()
	vp.virtual_geometry_error_threshold = float(args.get("thr", "1.0"))
	vp.virtual_geometry_shadow_error_threshold = float(args.get("thrs", "1.0"))
	vp.virtual_geometry_enabled = mode != "normal"
	vp.use_taa = args.get("taa", "0") == "1"
	if args.get("fsr2", "0") == "1":
		vp.scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR2
		vp.scaling_3d_scale = 0.77
	match mode:
		"clusters": vp.debug_draw = Viewport.DEBUG_DRAW_VIRTUAL_GEOMETRY_CLUSTERS
		"levels": vp.debug_draw = Viewport.DEBUG_DRAW_VIRTUAL_GEOMETRY_LEVELS
	RenderingServer.viewport_set_measure_render_time(vp.get_viewport_rid(), true)
	frames_target = int(args.get("frames", "130"))

# The bind pose height of a bone: the chain climbs the body from its feet (the body is two metres tall, centred on 0).
func _rest_y(b: int) -> float:
	return -1.0 + 2.0 * float(b) / float(bone_count - 1)

func build_body(detail: int) -> ArrayMesh:
	var capsule := CapsuleMesh.new()
	capsule.radius = 0.32
	capsule.height = 2.0
	capsule.radial_segments = detail * 2
	capsule.rings = detail
	var arrays := capsule.get_mesh_arrays()
	var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var noise := FastNoiseLite.new()
	noise.frequency = 1.3
	noise.fractal_octaves = 5
	var out := PackedVector3Array()
	out.resize(verts.size())
	for i in verts.size():
		var v := verts[i]
		var d := Vector3(v.x, 0.0, v.z).normalized()
		out[i] = v + d * (0.05 * noise.get_noise_3dv(v * 3.0) + 0.006 * noise.get_noise_3dv(v * 17.0))
	arrays[Mesh.ARRAY_VERTEX] = out
	var st := SurfaceTool.new()
	st.create_from_arrays(arrays)
	st.generate_normals()
	arrays = st.commit_to_arrays()
	var count: int = arrays[Mesh.ARRAY_VERTEX].size()
	# Skin: each vertex follows the two bones of the segment of the body it is in, blended along it.
	var bones := PackedInt32Array()
	var weights := PackedFloat32Array()
	bones.resize(count * 4)
	weights.resize(count * 4)
	var span := float(bone_count - 1)
	for i in count:
		var t := clampf((arrays[Mesh.ARRAY_VERTEX][i].y + 1.0) * 0.5, 0.0, 1.0) * span
		var b0 := mini(int(floor(t)), bone_count - 2)
		var w1 := clampf(t - float(b0), 0.0, 1.0)
		w1 = w1 * w1 * (3.0 - 2.0 * w1)
		bones[i * 4 + 0] = b0
		bones[i * 4 + 1] = b0 + 1
		weights[i * 4 + 0] = 1.0 - w1
		weights[i * 4 + 1] = w1
	arrays[Mesh.ARRAY_BONES] = bones
	arrays[Mesh.ARRAY_WEIGHTS] = weights
	var mesh := ArrayMesh.new()
	var shapes: Array = []
	if use_shapes:
		mesh.add_blend_shape("bulge")
		mesh.blend_shape_mode = Mesh.BLEND_SHAPE_MODE_RELATIVE
		var bs := arrays.duplicate()
		var bv := PackedVector3Array()
		bv.resize(count)
		var src: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		for i in count:
			var v := src[i]
			var d := Vector3(v.x, 0.0, v.z).normalized()
			bv[i] = d * 0.18 * exp(-pow((v.y - 0.3) * 2.2, 2.0))
		bs[Mesh.ARRAY_VERTEX] = bv
		bs[Mesh.ARRAY_NORMAL] = arrays[Mesh.ARRAY_NORMAL]
		bs[Mesh.ARRAY_TANGENT] = null
		bs[Mesh.ARRAY_TEX_UV] = null
		bs[Mesh.ARRAY_INDEX] = null
		bs[Mesh.ARRAY_BONES] = null
		bs[Mesh.ARRAY_WEIGHTS] = null
		shapes.append(bs)
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays, shapes)
	print("body: ", mesh.surface_get_array_len(0), " vertices, ", mesh.surface_get_array_index_len(0) / 3, " triangles, ", bone_count, " bones")
	return mesh

func _pose(f: int) -> void:
	var t := float(f) / 30.0
	var k := 0
	for sk in skeletons:
		var phase := float(k) * 0.37
		k += 1
		for b in range(1, bone_count):
			var q := Quaternion(Vector3.FORWARD, 0.42 * sin(t * 1.7 + phase + float(b) * 0.9)) * Quaternion(Vector3.RIGHT, 0.3 * sin(t * 1.1 + phase * 1.7 + float(b) * 1.3))
			sk.set_bone_pose_rotation(b, q)
		sk.set_bone_pose_position(0, Vector3(shift, -1.0 + 0.08 * sin(t * 2.3 + phase), 0.0))
	if use_shapes:
		var j := 0
		for mi in meshinstances:
			mi.set_blend_shape_value(0, 0.5 + 0.5 * sin(t * 1.9 + float(j) * 0.51))
			j += 1

func _process(_d: float) -> void:
	var now := Time.get_ticks_usec()
	frame += 1
	var freeze := int(args.get("freeze", "0"))
	if args.get("anim", "1") == "1" and (freeze == 0 or frame <= freeze):
		_pose(frame)
	if frame > 60:
		cpu_ms += (now - last_t) / 1000.0
		gpu_ms += RenderingServer.viewport_get_measured_render_time_gpu(get_viewport().get_viewport_rid())
		prims += RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME)
	last_t = now
	if args.has("seq") and frame >= 60 and frame < 60 + int(args.get("seqn", "60")) and (frame - 60) % int(args.get("every", "1")) == 0:
		get_viewport().get_texture().get_image().save_png("%s/f%04d.png" % [args["seq"], frame - 60])
	if args.has("shot") and frame == 70:
		get_viewport().get_texture().get_image().save_png(args["shot"])
		print("saved ", args["shot"])
	if frame >= 60 + frames_target:
		var n := float(frames_target)
		print("RESULT mode=%s n=%s frame_ms=%.3f gpu_ms=%.3f primitives_reported=%d" % [args.get("mode", "vg"), args.get("n", "10"), cpu_ms / n, gpu_ms / n, prims / frames_target])
		var info: Dictionary = RenderingServer.virtual_geometry_get_streaming_info()
		print("VGMEM buffer_mb=%.2f video_mb=%.2f pool_mb=%.3f resident=%d total=%d" % [
			RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_BUFFER_MEM_USED) / 1048576.0,
			RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_VIDEO_MEM_USED) / 1048576.0,
			info.get("pool_bytes", 0) / 1048576.0, info.get("resident_pages", 0), info.get("total_pages", 0)])
		get_tree().quit()
