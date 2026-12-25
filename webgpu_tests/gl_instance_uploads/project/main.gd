# What the Compatibility renderer uploads for MultiMeshes and particles. The page's query (or the Q variable) picks:
#   mode=count&kind=particles&n=200           n particle systems, stepping every frame.
#   mode=count&kind=multimesh&n=500           n still MultiMeshes of 1000 instances.
#   mode=count&kind=buffer&n=500&still=0      the same with colours and custom data, a tenth given a new buffer each frame.
#   mode=shot&case=fields                     a picture; with churn=1 the attractors and colliders (or the buffer) reach the
#                                             same final state only after the first particles have been stepped.
#   mode=bench&kind=...                       render times, printed as BENCH {...}.
extends Node

const INSTANCES := 1000
const AMOUNT := 64

var query := {}
var mode := "count"
var kind := "particles"
var case_name := "fields"
var still := true
var churn := false
var n := 200
var frame := 0
var holder: Node3D
var multimeshes: Array[MultiMesh] = []
var buffers: Array[PackedFloat32Array] = []
var bench_frames := 0
var bench_cpu := 0.0
var bench_gpu := 0.0
var bench_start := 0


func _ready() -> void:
	var search := str(JavaScriptBridge.eval("location.search")) if OS.has_feature("web") else OS.get_environment("Q")
	for part in search.trim_prefix("?").split("&", false):
		query[part.get_slice("=", 0)] = part.get_slice("=", 1)
	mode = query.get("mode", mode)
	kind = query.get("kind", kind)
	case_name = query.get("case", case_name)
	still = query.get("still", "1") == "1"
	churn = query.get("churn", "0") == "1"
	n = int(query.get("n", str(n)))
	if mode == "bench" and not OS.has_feature("web"):
		DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
		Engine.max_fps = 0
		RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	_build_world()
	if mode == "shot":
		_build_case()
	else:
		_fill()


func _build_world() -> void:
	var camera := Camera3D.new()
	camera.position = Vector3(0, 9, 14)
	add_child(camera)
	camera.look_at(Vector3.ZERO)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-55, 30, 0)
	add_child(sun)
	holder = Node3D.new()
	add_child(holder)


func _spot(i: int, total: int) -> Vector3:
	var side := ceili(sqrt(float(total)))
	var step := 16.0 / side
	return Vector3((i % side) - (side - 1) * 0.5, 0.0, (i / side) - (side - 1) * 0.5) * step


func _mesh(size: float) -> QuadMesh:
	var mesh := QuadMesh.new()
	mesh.size = Vector2(size, size)
	var material := StandardMaterial3D.new()
	material.vertex_color_use_as_albedo = true
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	mesh.material = material
	return mesh


# The layout of MultiMesh.buffer: the rows of a 3x4 transform, then the colour and custom data if there are any.
func _buffer(instances: int, colored: bool, phase: float) -> PackedFloat32Array:
	var stride := 20 if colored else 12
	var data := PackedFloat32Array()
	data.resize(instances * stride)
	for j in instances:
		var angle := j * 2.4 + phase
		var radius := 0.6 * sqrt(float(j + 1) / instances)
		var at := j * stride
		data[at] = 1.0
		data[at + 3] = cos(angle) * radius
		data[at + 5] = 1.0
		data[at + 7] = 0.001 * j
		data[at + 10] = 1.0
		data[at + 11] = sin(angle) * radius
		if colored:
			var color := Color.from_hsv(fmod(j * 0.27 + phase, 1.0), 0.8, 1.0)
			data[at + 12] = color.r
			data[at + 13] = color.g
			data[at + 14] = color.b
			data[at + 15] = 1.0
			data[at + 16] = fmod(j * 0.1, 1.0)
	return data


func _add_multimesh(instances: int, colored: bool, mesh: Mesh, at: Vector3) -> MultiMesh:
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.use_colors = colored
	mm.use_custom_data = colored
	mm.mesh = mesh
	mm.instance_count = instances
	var node := MultiMeshInstance3D.new()
	node.multimesh = mm
	node.position = at
	holder.add_child(node)
	multimeshes.push_back(mm)
	return mm


func _add_particles(amount: int, mesh: Mesh, at: Vector3) -> GPUParticles3D:
	var node := GPUParticles3D.new()
	var process := ParticleProcessMaterial.new()
	process.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_BOX
	process.emission_box_extents = Vector3(0.6, 0.3, 0.6)
	process.gravity = Vector3(0, -1.5, 0)
	process.hue_variation_min = -1.0
	process.hue_variation_max = 1.0
	process.color = Color(1.0, 0.4, 0.4)
	process.collision_mode = ParticleProcessMaterial.COLLISION_RIGID
	node.process_material = process
	node.draw_pass_1 = mesh
	node.amount = amount
	node.lifetime = 1000.0
	node.explosiveness = 1.0
	node.use_fixed_seed = true
	node.seed = 7
	node.fixed_fps = 0
	node.interpolate = false
	node.visibility_aabb = AABB(Vector3(-10, -10, -10), Vector3(20, 20, 20))
	node.position = at
	if mode == "shot":
		_freeze(node)
	holder.add_child(node)
	return node


# The same fixed number of steps every time: two preprocessed seconds, then nothing. Set when the node is made: setting
# fixed_fps later frees the system's buffers, and its uniform block would be uploaded whole again.
func _freeze(node: Node) -> void:
	node.fixed_fps = 30
	node.preprocess = 2.0
	node.speed_scale = 0.0


func _fill() -> void:
	var mesh := _mesh(0.05)
	for i in n:
		if kind == "particles":
			_add_particles(AMOUNT, mesh, _spot(i, n))
		else:
			var mm := _add_multimesh(INSTANCES, kind == "buffer", mesh, _spot(i, n))
			mm.buffer = _buffer(INSTANCES, kind == "buffer", 0.0)
	if kind == "buffer" and not still:
		for phase in [1.0, 2.0]:
			buffers.push_back(_buffer(INSTANCES, true, phase))


# Attractors and colliders, or (churn) other ones that are moved to the same places later.
func _fields(final: bool) -> void:
	for child in holder.get_children():
		if child is GPUParticlesCollision3D or child is GPUParticlesAttractor3D:
			holder.remove_child(child)
			child.free()
	var attractors := 0 if case_name == "collide" or case_name == "plain" else 2
	var colliders := 0 if case_name == "attract" or case_name == "plain" else 3
	if not final:
		# Fewer attractors and more colliders than at the end, all elsewhere.
		attractors = mini(attractors, 1)
		colliders = colliders + 2 if colliders > 0 else 0
	var shift := Vector3.ZERO if final else Vector3(0.0, 0.0, 30.0)
	for i in attractors:
		var attractor: GPUParticlesAttractor3D
		if i == 0:
			attractor = GPUParticlesAttractorSphere3D.new()
			attractor.radius = 4.0
		else:
			attractor = GPUParticlesAttractorBox3D.new()
			attractor.size = Vector3(5, 5, 5)
		attractor.strength = 6.0 if i == 0 else -4.0
		attractor.position = Vector3(-3.0 + 6.0 * i, 1.0, 0.0) + shift
		holder.add_child(attractor)
	for i in colliders:
		var collider: GPUParticlesCollision3D
		if i % 2 == 0:
			collider = GPUParticlesCollisionSphere3D.new()
			collider.radius = 1.2
		else:
			collider = GPUParticlesCollisionBox3D.new()
			collider.size = Vector3(6, 0.5, 6)
		collider.position = Vector3(-4.0 + 4.0 * i, -1.0, 0.0) + shift
		holder.add_child(collider)


func _particles_2d() -> void:
	var texture := GradientTexture2D.new()
	texture.width = 6
	texture.height = 6
	var node := GPUParticles2D.new()
	var process := ParticleProcessMaterial.new()
	process.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_BOX
	process.emission_box_extents = Vector3(200, 10, 1)
	process.gravity = Vector3(0, 120, 0)
	process.collision_mode = ParticleProcessMaterial.COLLISION_RIGID
	node.process_material = process
	node.texture = texture
	node.amount = 200
	node.lifetime = 1000.0
	node.explosiveness = 1.0
	node.use_fixed_seed = true
	node.seed = 7
	node.fixed_fps = 0
	node.interpolate = false
	node.visibility_rect = Rect2(-320, -180, 640, 360)
	node.position = Vector2(320, 80)
	_freeze(node)
	add_child(node)
	var occluder := LightOccluder2D.new()
	var polygon := OccluderPolygon2D.new()
	polygon.polygon = PackedVector2Array([Vector2(200, 180), Vector2(440, 220), Vector2(440, 250), Vector2(200, 210)])
	occluder.occluder = polygon
	add_child(occluder)


func _particle_nodes() -> Array:
	var out := []
	for child in holder.get_children() + get_children():
		if child is GPUParticles3D or child is GPUParticles2D:
			out.push_back(child)
	return out


func _build_case() -> void:
	match case_name:
		"sdf2d":
			_particles_2d()
		"buffer":
			var mesh := _mesh(0.35)
			for i in 9:
				var mm := _add_multimesh(12, true, mesh, _spot(i, 9))
				mm.buffer = _buffer(12, true, 0.3 if churn else 0.0)
		_:
			var mesh := _mesh(0.18)
			for i in 9:
				_add_particles(48, mesh, _spot(i, 9))
			_fields(not churn)


func _process(_delta: float) -> void:
	frame += 1
	if mode == "shot":
		if frame == 8 and churn:
			if case_name == "buffer":
				for mm in multimeshes:
					mm.buffer = _buffer(12, true, 0.0)
			elif case_name != "sdf2d":
				_fields(true)
		if frame == 12:
			# Stepped again from the start, now with the final attractors and colliders.
			for node in _particle_nodes():
				node.restart(true)
	elif not buffers.is_empty():
		var tenth := multimeshes.size() / 10
		for i in tenth:
			multimeshes[(frame % 10) * tenth + i].buffer = buffers[(frame / 10) % 2]
	if mode == "bench" and not OS.has_feature("web") and frame > 60:
		if bench_frames == 0:
			bench_start = Time.get_ticks_usec()
		var rid := get_viewport().get_viewport_rid()
		bench_cpu += RenderingServer.viewport_get_measured_render_time_cpu(rid) + RenderingServer.get_frame_setup_time_cpu()
		bench_gpu += RenderingServer.viewport_get_measured_render_time_gpu(rid)
		bench_frames += 1
		if bench_frames == 600:
			print("BENCH ", JSON.stringify({"cpu": bench_cpu / 600, "gpu": bench_gpu / 600,
					"frame": (Time.get_ticks_usec() - bench_start) / 599000.0, "adapter": RenderingServer.get_video_adapter_name()}))
			get_tree().quit()
	if frame == 40:
		if OS.has_feature("web"):
			JavaScriptBridge.eval("window.__ready = true")
		elif mode == "shot":
			await RenderingServer.frame_post_draw
			get_viewport().get_texture().get_image().save_png(OS.get_environment("SHOT"))
			get_tree().quit()
