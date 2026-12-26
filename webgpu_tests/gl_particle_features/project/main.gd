# Particle features in the Compatibility renderer: vector field attractors, SDF colliders, `emit_particle()` and emission
# interpolation. The page's query (or the Q variable) picks:
#   mode=shot&case=field|sdf|emit|emit2d|interp  particles stepped a known number of times, then one picture, "a", to
#                                               window.__shots, or SHOTDIR.
#   mode=count&case=plain|field|sdf|emit|interp  the same systems stepping every frame, for the WebGL call counts.
#   mode=bench&case=...&n=...                    render times with `n` of them, printed as BENCH {...}.
#   mode=frames&case=...                         a picture of every other frame as the particles move, for the look videos.
extends Node

var query := {}
var mode := "shot"
var case_name := "field"
var n := 1
var frame := 0
var nodes: Array = []
var bench_frames := 0
var bench_cpu := 0.0
var bench_gpu := 0.0
var bench_start := 0
var emitted := 0

const STILL := """
shader_type particles;

void start() {
	float i = float(INDEX);
	vec3 at = vec3((mod(i, 25.0) - 12.0) * 0.2, (floor(i / 25.0) - 3.5) * 0.3, 0.0);
	TRANSFORM = mat4(1.0);
	TRANSFORM[3].xyz = at;
	VELOCITY = vec3(0.0);
	COLOR = vec4(fract(vec3(i * 0.6180340, i * 0.2317 + 0.3, i * 0.1370 + 0.6)), 1.0);
}

void process() {
	VELOCITY += ATTRACTOR_FORCE * DELTA;
}
"""

const FALL := """
shader_type particles;

void start() {
	float i = float(INDEX);
	TRANSFORM = mat4(1.0);
	TRANSFORM[3].xyz = vec3((mod(i, 40.0) - 19.5) * 0.12, 0.6 + floor(i / 40.0) * 0.22, 0.0);
	VELOCITY = vec3(0.0, -0.8, 0.0);
	COLOR = vec4(fract(vec3(i * 0.6180340, i * 0.2317 + 0.3, i * 0.1370 + 0.6)), 1.0);
}

void process() {
	if (COLLIDED) {
		TRANSFORM[3].xyz += COLLISION_NORMAL * COLLISION_DEPTH;
		VELOCITY = vec3(0.0);
	} else {
		VELOCITY.y -= 0.4 * DELTA;
		VELOCITY += ATTRACTOR_FORCE * DELTA;
	}
}
"""

const ASKED := """
shader_type particles;

void start() {
	if (RESTART_POSITION) {
		TRANSFORM[3].xyz = vec3(0.0, -1.6, 0.0);
	}
	if (RESTART_COLOR) {
		COLOR = vec4(0.2, 0.3, 1.0, 1.0);
	}
	if (RESTART_VELOCITY) {
		VELOCITY = vec3(0.0);
	}
}

void process() {
}
"""

const ASKED_2D := """
shader_type particles;

void start() {
	if (RESTART_POSITION) {
		TRANSFORM[3].xy = vec2(0.0, 150.0);
	}
	if (RESTART_COLOR) {
		COLOR = vec4(0.2, 0.3, 1.0, 1.0);
	}
	if (RESTART_VELOCITY) {
		VELOCITY = vec3(0.0);
	}
}

void process() {
}
"""

const TRAIL := """
shader_type particles;

void start() {
	TRANSFORM = mat4(1.0);
	TRANSFORM[3].xyz = EMISSION_TRANSFORM[3].xyz + vec3(0.0, float(INDEX % 10u) * 0.12 - 0.5, 0.0);
	VELOCITY = vec3(0.0);
	COLOR = vec4(fract(vec3(float(INDEX) * 0.6180340, float(INDEX) * 0.2317 + 0.3, 0.8)), 1.0);
}

void process() {
}
"""

# Sub-emitters. A parent's particles move right and ask for a child particle every step (`sub_constant`).
const DRIFT := """
shader_type particles;

void start() {
	TRANSFORM = mat4(1.0);
	TRANSFORM[3].xyz = vec3(-2.6 + float(INDEX % 3u) * 0.11, float(INDEX) * 0.27 - 1.5, 0.0);
	VELOCITY = vec3(3.0, 0.0, 0.0);
	COLOR = vec4(1.0);
}

void process() {
	// Every other parent passes on a colour, the others a custom value the child makes its colour from.
	uint passed = INDEX % 2u == 0u ? FLAG_EMIT_COLOR : FLAG_EMIT_CUSTOM;
	vec4 hue = vec4(fract(vec3(float(INDEX) * 0.6180340, float(INDEX) * 0.2317 + 0.3, float(INDEX) * 0.1370 + 0.6)), 1.0);
	emit_subparticle(TRANSFORM, vec3(0.0, 0.25, 0.0), hue, hue.brga, FLAG_EMIT_POSITION | FLAG_EMIT_VELOCITY | passed);
}
"""

# What a child makes of it. A child is told apart by where it is, not by which particle it is: the renderers hand requests
# out in different orders.
const CHILD := """
shader_type particles;

void start() {
	if (RESTART_COLOR) {
		// Nothing passed on (a fountain's child): the same dim grey for each, to count them by.
		COLOR = RESTART_CUSTOM ? vec4(0.2, 0.2, 0.2, 1.0) : CUSTOM;
	}
	if (RESTART_VELOCITY) {
		VELOCITY = vec3(0.0);
	}
}

void process() {
}
"""


func _ready() -> void:
	var search := str(JavaScriptBridge.eval("location.search")) if OS.has_feature("web") else OS.get_environment("Q")
	for part in search.trim_prefix("?").split("&", false):
		query[part.get_slice("=", 0)] = part.get_slice("=", 1)
	mode = query.get("mode", mode)
	case_name = query.get("case", case_name)
	n = int(query.get("n", str(n)))
	if mode == "bench" and not OS.has_feature("web"):
		DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
		Engine.max_fps = 0
		RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	var camera := Camera3D.new()
	camera.projection = Camera3D.PROJECTION_ORTHOGONAL
	camera.size = 4.5
	camera.position = Vector3(0, 0, 8)
	add_child(camera)
	camera.current = true
	for i in n:
		_build(case_name, i)
	if mode == "shot":
		_shoot()
	elif mode == "frames":
		_record()


func _mesh(size: float) -> QuadMesh:
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.vertex_color_use_as_albedo = true
	material.vertex_color_is_srgb = true
	var mesh := QuadMesh.new()
	mesh.size = Vector2(size, size)
	mesh.material = material
	return mesh


func _particles(code: String, count: int, size: float) -> GPUParticles3D:
	var shader := Shader.new()
	shader.code = code
	var process := ShaderMaterial.new()
	process.shader = shader
	var node := GPUParticles3D.new()
	node.process_material = process
	node.draw_pass_1 = _mesh(size)
	node.amount = count
	node.lifetime = 20.0
	node.use_fixed_seed = true
	node.seed = 7
	node.interpolate = false
	node.visibility_aabb = AABB(Vector3(-10, -10, -10), Vector3(20, 20, 20))
	node.fixed_fps = 10
	add_child(node)
	nodes.push_back(node)
	return node


# A volume of `side` cubed texels, `value` given each texel's centre in -1..1.
func _volume(side: int, format: int, value: Callable) -> ImageTexture3D:
	var images: Array[Image] = []
	for z in side:
		var image := Image.create_empty(side, side, false, format)
		for y in side:
			for x in side:
				var at := (Vector3(x, y, z) + Vector3(0.5, 0.5, 0.5)) / side * 2.0 - Vector3.ONE
				image.set_pixel(x, y, value.call(at))
		images.push_back(image)
	var texture := ImageTexture3D.new()
	texture.create(format, side, side, side, false, images)
	return texture


func _vortex(size: Vector3, at: Vector3, strength: float) -> void:
	var field := GPUParticlesAttractorVectorField3D.new()
	field.size = size
	field.position = at
	field.strength = strength
	field.texture = _volume(16, Image.FORMAT_RGB8, func(p: Vector3) -> Color:
		# The shader reads `1 - 2 * texel` and pulls against it.
		var force := Vector3(-p.y, p.x, 0.0)
		return Color(0.5 - force.x * 0.5, 0.5 - force.y * 0.5, 0.5))
	add_child(field)


func _sdf(at: Vector3, box: bool) -> void:
	var collider := GPUParticlesCollisionSDF3D.new()
	collider.size = Vector3(2, 2, 2)
	collider.position = at
	collider.texture = _volume(32, Image.FORMAT_RF, func(p: Vector3) -> Color:
		var d := p.length() - 0.7
		if box:
			# A box turned an eighth, so that only an SDF can describe it here.
			var q := p.rotated(Vector3(0, 0, 1), PI / 4.0).abs() - Vector3(0.5, 0.5, 0.5)
			d = q.max(Vector3.ZERO).length() + minf(maxf(q.x, maxf(q.y, q.z)), 0.0)
		return Color(d, 0, 0))
	add_child(collider)


# Additive, so that how many sit in one place shows.
func _added(node: GPUParticles3D) -> void:
	var material: StandardMaterial3D = node.draw_pass_1.surface_get_material(0)
	material.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA


# A parent and the system it spawns in.
func _sub_emitters(parent: GPUParticles3D, amount: int, size: float) -> void:
	var child := _particles(CHILD, amount, size)
	child.emitting = false
	child.fract_delta = false
	parent.fract_delta = false
	parent.sub_emitter = parent.get_path_to(child)


# A parent with a `ParticleProcessMaterial`: a fountain, its particles asking for `count` children when they end or land.
func _fountain(sub_mode: int, count: int) -> GPUParticles3D:
	var node := _particles(STILL, 24, 0.06)
	var process := ParticleProcessMaterial.new()
	process.particle_flag_disable_z = true
	process.direction = Vector3(0, 1, 0)
	process.spread = 60.0
	process.initial_velocity_min = 2.5
	process.initial_velocity_max = 3.5
	process.gravity = Vector3(0, -6, 0)
	process.color = Color(0.5, 0.5, 0.5)
	process.sub_emitter_mode = sub_mode
	process.sub_emitter_amount_at_end = count
	process.sub_emitter_amount_at_collision = count
	process.sub_emitter_keep_velocity = true
	if sub_mode == ParticleProcessMaterial.SUB_EMITTER_AT_COLLISION:
		process.collision_mode = ParticleProcessMaterial.COLLISION_HIDE_ON_CONTACT
	node.process_material = process
	node.explosiveness = 1.0
	node.one_shot = true
	return node


func _build(kind: String, index: int) -> void:
	var offset := Vector3((index % 10) * 0.001, (index / 10) * 0.001, 0.0)
	match kind:
		"plain", "field":
			var node := _particles(STILL, 200, 0.12)
			node.position = offset
			node.explosiveness = 1.0
			if kind == "field" and index == 0:
				_vortex(Vector3(5, 3, 2), Vector3.ZERO, 0.6)
		"sdf":
			var node := _particles(FALL, 200, 0.09)
			node.position = offset
			node.explosiveness = 1.0
			node.collision_base_size = 0.05
			if index == 0:
				_sdf(Vector3(-1.2, -0.7, 0), false)
				_sdf(Vector3(1.2, -0.7, 0), true)
				_vortex(Vector3(1.6, 1.0, 1.0), Vector3(0, 0.6, 0), 0.8)
		"emit":
			var node := _particles(ASKED, 100, 0.13)
			node.position = offset
			node.emitting = false
		"emit2d":
			var shader := Shader.new()
			shader.code = ASKED_2D
			var process := ShaderMaterial.new()
			process.shader = shader
			var node := GPUParticles2D.new()
			node.process_material = process
			var image := Image.create_empty(12, 12, false, Image.FORMAT_RGBA8)
			image.fill(Color.WHITE)
			node.texture = ImageTexture.create_from_image(image)
			node.amount = 100
			node.lifetime = 20.0
			node.interpolate = false
			node.visibility_rect = Rect2(-320, -180, 640, 360)
			node.position = Vector2(320, 180)
			node.fixed_fps = 10
			node.emitting = false
			add_child(node)
			nodes.push_back(node)
		"sub_constant":
			var parent := _particles(DRIFT, 12, 0.1)
			parent.explosiveness = 1.0
			parent.position = offset
			_sub_emitters(parent, 200, 0.09)
		"sub_end":
			var parent := _fountain(ParticleProcessMaterial.SUB_EMITTER_AT_END, 3)
			parent.lifetime = 0.95
			parent.position = offset + Vector3(0, -0.6, 0)
			_sub_emitters(parent, 200, 0.16)
			_added(nodes[1])
		"sub_collision":
			var parent := _fountain(ParticleProcessMaterial.SUB_EMITTER_AT_COLLISION, 3)
			parent.lifetime = 4.0
			parent.collision_base_size = 0.03
			parent.position = offset
			var floor_box := GPUParticlesCollisionBox3D.new()
			floor_box.size = Vector3(8, 1, 2)
			floor_box.position = Vector3(0, -1.6, 0)
			add_child(floor_box)
			_sub_emitters(parent, 200, 0.16)
			_added(nodes[1])
		"sub2d", "sub2d_start", "sub2d_twice":
			# The `_start` case copies the whole transform in `start()`, writes one component of the copy and copies it back;
			# `_twice` does that and copies it again to ask for the child (NVIDIA's compiler lost such writes, tasks 1000, 1023).
			var copy_in_start := "" if case_name == "sub2d" else """
		mat4 moved = TRANSFORM;
		moved[3].x += 20.0;
		TRANSFORM = moved;"""
			var ask := "emit_subparticle(TRANSFORM, vec3(0.0), vec4(0.0), vec4(0.0), FLAG_EMIT_POSITION);"
			if case_name != "sub2d_start":
				ask = """mat4 below = TRANSFORM;
		below[3].y += 16.0;
		emit_subparticle(below, vec3(0.0), vec4(0.0), vec4(0.0), FLAG_EMIT_POSITION);"""
			# Time is not stepped by hand in 2D: a burst of parents that stand still, each asking for one child that stays.
			var nodes_2d: Array[GPUParticles2D] = []
			for i in 2:
				var shader := Shader.new()
				shader.code = """
shader_type particles;

void start() {
	if (RESTART_POSITION) {
		TRANSFORM[3].xy = vec2(float(INDEX %% 10u) * 50.0 - 225.0, float(INDEX / 10u) * 40.0 - 100.0);
		CUSTOM.y = 0.0;%s
	}
	if (RESTART_COLOR) {
		COLOR = vec4(fract(vec3(TRANSFORM[3].x * 0.0061, TRANSFORM[3].y * 0.0137 + 0.3, 0.7)), 1.0);
	}
	if (RESTART_VELOCITY) {
		VELOCITY = vec3(0.0);
	}
}

void process() {
	if (%s && CUSTOM.y == 0.0) {
		CUSTOM.y = 1.0;
		%s
	}
}
""" % [copy_in_start, "true" if i == 0 else "false", ask]
				var process := ShaderMaterial.new()
				process.shader = shader
				var node := GPUParticles2D.new()
				node.process_material = process
				var image := Image.create_empty(12, 12, false, Image.FORMAT_RGBA8)
				image.fill(Color.WHITE)
				node.texture = ImageTexture.create_from_image(image)
				node.amount = 40
				node.lifetime = 20.0
				node.explosiveness = 1.0
				node.interpolate = false
				node.fract_delta = false
				node.visibility_rect = Rect2(-320, -180, 640, 360)
				node.position = Vector2(320, 180)
				node.local_coords = true
				node.fixed_fps = 10
				node.emitting = i == 0
				add_child(node)
				nodes.push_back(node)
				nodes_2d.push_back(node)
			nodes_2d[0].sub_emitter = nodes_2d[0].get_path_to(nodes_2d[1])
		"interp":
			# 197 so that no particle's phase falls on a step's edge, where the GPU's rounding decides which step it is in.
			var node := _particles(TRAIL, 197, 0.08)
			node.lifetime = 2.0
			node.fract_delta = true
			node.interpolate_emission = true
			node.position = Vector3(-2.4, offset.y, 0)


# Request `i` of the emit case: a grid, some leaving position, colour or velocity to the shader, some scaled.
func _emit(node: GPUParticles3D, i: int) -> void:
	var flags := GPUParticles3D.EMIT_FLAG_POSITION | GPUParticles3D.EMIT_FLAG_VELOCITY | GPUParticles3D.EMIT_FLAG_COLOR
	var at := Transform3D(Basis(), Vector3((i % 12 - 5.5) * 0.3, 1.6 - (i / 12) * 0.28, 0.0))
	if i % 13 == 5:
		flags &= ~GPUParticles3D.EMIT_FLAG_COLOR
	if i % 29 == 7:
		flags &= ~GPUParticles3D.EMIT_FLAG_POSITION
	if i % 7 == 3:
		flags |= GPUParticles3D.EMIT_FLAG_ROTATION_SCALE
		at.basis = Basis(Vector3(0, 0, 1), 0.6).scaled(Vector3(1.4, 0.6, 1.0))
	var color := Color.from_hsv(fmod(i * 0.618034, 1.0), 0.8, 1.0)
	node.emit_particle(at, Vector3(0.3, 0.0, 0.0), color, Color(0, 0, 0, 0), flags)


func _emit_2d(node: GPUParticles2D, i: int) -> void:
	var at := Transform2D(0.0, Vector2(320 + (i % 12 - 5.5) * 44.0, 30 + (i / 12) * 30.0))
	var color := Color.from_hsv(fmod(i * 0.618034, 1.0), 0.8, 1.0)
	node.emit_particle(at, Vector2.ZERO, color, Color(0, 0, 0, 0),
			GPUParticles2D.EMIT_FLAG_POSITION | GPUParticles2D.EMIT_FLAG_COLOR)


func _wait(frames: int) -> void:
	for i in frames:
		await get_tree().process_frame


func _picture(name: String) -> void:
	var image := get_viewport().get_texture().get_image()
	if OS.has_feature("web"):
		JavaScriptBridge.eval("(window.__shots ||= {})['%s'] = '%s'" % [name, Marshalls.raw_to_base64(image.save_png_to_buffer())])
	else:
		image.save_png(OS.get_environment("SHOTDIR").path_join("%s_%s.png" % [case_name, name]))


func _finish() -> void:
	if OS.has_feature("web"):
		JavaScriptBridge.eval("window.__ready = true")
	else:
		get_tree().quit()


func _shoot() -> void:
	if case_name.begins_with("sub_"):
		_shoot_sub()
		return
	for node in nodes:
		# GPUParticles2D gives no way to step its particles without turning emitting on: they run on time, so nothing moves.
		node.speed_scale = 1.0 if node is GPUParticles2D else 0.0
	await _wait(5)
	if case_name.begins_with("sub2d"):
		await get_tree().create_timer(0.8).timeout
	match case_name:
		"field", "sdf":
			# Started again now that the attractors and colliders are paired with it, then stepped all at once.
			for node in nodes:
				node.preprocess = 2.0 if case_name == "field" else 3.0
				node.restart(true)
				node.speed_scale = 0.0
		"emit", "emit2d":
			# Every renderer past the system's first step: Forward+ takes one on a cleared system even at speed 0.
			if case_name == "emit":
				RenderingServer.particles_request_process_time(nodes[0].get_base(), 0.1)
				await _wait(3)
			# Two batches: more than the particles left the second time, so 100 of the 120 are made.
			for batch in 2:
				for i in 60:
					if case_name == "emit":
						_emit(nodes[0], batch * 60 + i)
					else:
						_emit_2d(nodes[0], batch * 60 + i)
				await _wait(3)
				if case_name == "emit2d":
					# Steps on time: long enough for one between the batches.
					await get_tree().create_timer(0.4).timeout
					continue
				# Not the node's request_particles_process(), which turns emitting on and so drops what was asked for.
				RenderingServer.particles_request_process_time(nodes[0].get_base(), 0.3)
				await _wait(3)
		"interp":
			# Restarted and stepped in one frame: Forward+ would otherwise step a cleared system once by itself.
			nodes[0].restart(true)
			nodes[0].request_particles_process(0.1)
			await _wait(3)
			for i in 9:
				nodes[0].position.x += 0.5
				await _wait(2)
				nodes[0].request_particles_process(0.1)
				await _wait(2)
	await _wait(10)
	await RenderingServer.frame_post_draw
	_picture("a")
	_finish()


# The parent a step, then the child a step, `SUB_STEPS` times: each renderer spawns the same particles at the same times.
func _shoot_sub() -> void:
	var parent: GPUParticles3D = nodes[0]
	var child: GPUParticles3D = nodes[1]
	parent.speed_scale = 0.0
	child.speed_scale = 0.0
	await _wait(5)
	parent.restart(true)
	for i in {"sub_constant": 14, "sub_end": 14, "sub_collision": 14}[case_name]:
		RenderingServer.particles_request_process_time(parent.get_base(), 0.1)
		await _wait(3)
		RenderingServer.particles_request_process_time(child.get_base(), 0.1)
		await _wait(3)
	await _wait(5)
	await RenderingServer.frame_post_draw
	_picture("a")
	_finish()


func _record() -> void:
	for node in nodes:
		if node is GPUParticles3D:
			node.fixed_fps = 30
	await _wait(5)
	if case_name == "field" or case_name == "sdf":
		for node in nodes:
			node.restart(true)
	elif case_name.begins_with("sub_"):
		nodes[0].restart(true)
	for i in 100:
		if case_name == "emit" or case_name == "emit2d":
			for k in 2:
				var next := (i * 2 + k) % 120
				if case_name == "emit":
					_emit(nodes[0], next)
				else:
					_emit_2d(nodes[0], next)
		elif case_name == "interp":
			nodes[0].position.x = sin(i * 0.12) * 2.4
		# The same pace on every renderer.
		await get_tree().create_timer(0.066).timeout
		await RenderingServer.frame_post_draw
		_picture("%03d" % i)
	_finish()


func _process(_delta: float) -> void:
	if mode == "shot" or mode == "frames":
		return
	frame += 1
	# Steady work, the same every frame.
	if frame > 5:
		for node in nodes:
			if case_name == "emit":
				for k in 4:
					_emit(node, emitted % 100)
					emitted += 1
			elif case_name == "interp":
				node.position.x = sin(frame * 0.05) * 2.4
	if mode == "count" and frame == 30 and OS.has_feature("web"):
		JavaScriptBridge.eval("window.__ready = true")
	if mode == "bench":
		if OS.has_feature("web"):
			if frame == 60:
				JavaScriptBridge.eval("window.__ready = true")
		elif frame > 60:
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
