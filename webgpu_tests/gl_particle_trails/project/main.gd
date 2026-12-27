# GPUParticles trails in the Compatibility renderer. The page's query (or the Q variable) picks:
#   mode=shot&case=ribbon|tube|billboard|local|reverse|lifetime|depth|custom|emit|trails2d    particles stepped a known number
#                                               of times, then one picture, "a", to window.__shots, or SHOTDIR.
#   mode=count&case=plain|ribbon|...            the same systems stepping every frame, for the WebGL call counts.
#   mode=bench&case=...&n=...                   render times with `n` systems, printed as BENCH {...}.
#   mode=frames&case=...                        a picture of every other frame as the particles move, for videos.
extends Node

const SHOT_TIME := 1.3

var query := {}
var mode := "shot"
var case_name := "ribbon"
var n := 1
var frame := 0
var nodes: Array = []
var bench_frames := 0
var bench_cpu := 0.0
var bench_gpu := 0.0
var bench_start := 0

# A fountain: every particle's path follows from its index alone.
const FOUNTAIN := """
shader_type particles;

void start() {
	float i = float(INDEX);
	TRANSFORM = mat4(1.0);
	TRANSFORM[3].xyz = vec3((mod(i, 6.0) - 2.5) * 0.5, -1.6 + floor(i / 6.0) * 0.15, (mod(i, 3.0) - 1.0) * 0.6);
	VELOCITY = vec3((mod(i, 4.0) - 1.5) * 0.9, 3.6 - mod(i, 5.0) * 0.25, 0.0);
	TRANSFORM = EMISSION_TRANSFORM * TRANSFORM;
	VELOCITY = (EMISSION_TRANSFORM * vec4(VELOCITY, 0.0)).xyz;
	COLOR = vec4(fract(vec3(i * 0.6180340, i * 0.2317 + 0.3, i * 0.1370 + 0.6)), 1.0);
	CUSTOM = vec4(fract(i * 0.37), 0.0, 0.0, 0.0);
	USERDATA1 = vec4(fract(i * 0.29), 0.5, 0.0, 0.0);
}

void process() {
	VELOCITY.y -= 3.5 * DELTA;
	COLOR.rgb = mix(COLOR.rgb, vec3(USERDATA1.x, USERDATA1.y, 1.0), DELTA * 0.8);
}
"""

# Only what emit_particle() asks for.
const ASKED := """
shader_type particles;

void start() {
	CUSTOM = vec4(0.5);
}

void process() {
	VELOCITY.y -= 3.5 * DELTA;
}
"""

const CUSTOM_DRAW := """
shader_type spatial;
render_mode unshaded, particle_trails, cull_disabled;

varying vec3 tint;

void vertex() {
	tint = vec3(INSTANCE_CUSTOM.x, COLOR.g, float(INSTANCE_ID % 3) * 0.5);
}

void fragment() {
	// The same color on both: Compatibility takes ALBEDO as sRGB.
	ALBEDO = OUTPUT_IS_SRGB ? tint : pow(tint, vec3(2.2));
}
"""

const FOUNTAIN_2D := """
shader_type particles;

void start() {
	float i = float(INDEX);
	TRANSFORM = mat4(1.0);
	TRANSFORM[3].xy = vec2((mod(i, 6.0) - 2.5) * 60.0, 100.0 + floor(i / 6.0) * 12.0);
	TRANSFORM = EMISSION_TRANSFORM * TRANSFORM;
	VELOCITY = vec3((mod(i, 4.0) - 1.5) * 70.0, -260.0 + mod(i, 5.0) * 18.0, 0.0);
	COLOR = vec4(fract(vec3(i * 0.6180340, i * 0.2317 + 0.3, i * 0.1370 + 0.6)), 1.0);
}

void process() {
	VELOCITY.y += 260.0 * DELTA;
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
	if case_name != "trails2d":
		var camera := Camera3D.new()
		camera.projection = Camera3D.PROJECTION_ORTHOGONAL
		camera.size = 4.5
		# Turned a little, so that camera facing alignment and view depth order have work to do.
		camera.position = Vector3(3, 0.5, 7)
		add_child(camera)
		camera.look_at(Vector3.ZERO)
		camera.current = true
	for i in n:
		_build(case_name, i)
	if mode == "bench":
		# A step every frame, to time.
		for node in nodes:
			node.fixed_fps = 0
	if mode == "shot":
		_shoot()
	elif mode == "frames":
		_record()


func _material(alpha: float) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.vertex_color_use_as_albedo = true
	material.vertex_color_is_srgb = true
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	material.use_particle_trails = true
	if alpha < 1.0:
		material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		material.albedo_color = Color(1, 1, 1, alpha)
	return material


func _ribbon(material: Material) -> RibbonTrailMesh:
	var mesh := RibbonTrailMesh.new()
	mesh.size = 0.16
	mesh.sections = 6
	mesh.section_length = 0.1
	mesh.section_segments = 3
	mesh.material = material
	return mesh


func _particles(code: String, count: int, mesh: Mesh) -> GPUParticles3D:
	var shader := Shader.new()
	shader.code = code
	var process := ShaderMaterial.new()
	process.shader = shader
	var node := GPUParticles3D.new()
	node.process_material = process
	node.draw_pass_1 = mesh
	node.amount = count
	node.lifetime = 2.0
	node.use_fixed_seed = true
	node.seed = 7
	node.interpolate = false
	node.visibility_aabb = AABB(Vector3(-10, -10, -10), Vector3(20, 20, 20))
	node.fixed_fps = 30
	node.trail_enabled = true
	node.trail_lifetime = 0.4
	add_child(node)
	nodes.push_back(node)
	return node


func _build(kind: String, index: int) -> void:
	match kind:
		"plain":
			var quad := QuadMesh.new()
			quad.size = Vector2(0.15, 0.15)
			quad.material = _material(1.0)
			quad.material.use_particle_trails = false
			var node := _particles(FOUNTAIN, 24, quad)
			node.trail_enabled = false
		"ribbon":
			_particles(FOUNTAIN, 24, _ribbon(_material(1.0)))
		"tube":
			var tube := TubeTrailMesh.new()
			tube.radius = 0.09
			tube.sections = 5
			tube.section_length = 0.1
			tube.section_rings = 3
			tube.material = _material(1.0)
			_particles(FOUNTAIN, 24, tube)
		"billboard":
			var material := _material(1.0)
			var mesh := _ribbon(material)
			mesh.shape = RibbonTrailMesh.SHAPE_FLAT
			var node := _particles(FOUNTAIN, 24, mesh)
			node.transform_align = GPUParticles3D.TRANSFORM_ALIGN_Z_BILLBOARD_Y_TO_VELOCITY
		"local":
			var node := _particles(FOUNTAIN, 24, _ribbon(_material(1.0)))
			node.local_coords = true
			node.rotation = Vector3(0.0, 0.4, 0.5)
			node.position = Vector3(0.3, 0.2, 0.0)
			node.scale = Vector3(0.8, 0.8, 0.8)
		"reverse", "lifetime", "depth":
			var node := _particles(FOUNTAIN, 36, _ribbon(_material(0.98)))
			node.draw_order = {"reverse": GPUParticles3D.DRAW_ORDER_REVERSE_LIFETIME, "lifetime": GPUParticles3D.DRAW_ORDER_LIFETIME, "depth": GPUParticles3D.DRAW_ORDER_VIEW_DEPTH}[kind]
		"custom":
			var shader := Shader.new()
			shader.code = CUSTOM_DRAW
			var material := ShaderMaterial.new()
			material.shader = shader
			_particles(FOUNTAIN, 24, _ribbon(material))
		"emit":
			var node := _particles(ASKED, 24, _ribbon(_material(1.0)))
			node.emitting = false
		"trails2d":
			var shader := Shader.new()
			shader.code = FOUNTAIN_2D
			var process := ShaderMaterial.new()
			process.shader = shader
			var node := GPUParticles2D.new()
			node.process_material = process
			node.amount = 24
			node.lifetime = 2.0
			node.use_fixed_seed = true
			node.seed = 7
			node.interpolate = false
			node.fixed_fps = 30
			node.position = Vector2(320, 180)
			node.visibility_rect = Rect2(-1000, -1000, 2000, 2000)
			node.trail_enabled = true
			node.trail_lifetime = 0.4
			node.trail_sections = 6
			node.trail_section_subdivisions = 3
			var image := Image.create(12, 4, false, Image.FORMAT_RGBA8)
			image.fill(Color.WHITE)
			node.texture = ImageTexture.create_from_image(image)
			add_child(node)
			nodes.push_back(node)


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
	await _wait(5)
	if case_name == "emit":
		var node: GPUParticles3D = nodes[0]
		node.speed_scale = 0.0
		await _wait(5)
		# Past the system's first step, then the requests, then the steps the trails grow in.
		RenderingServer.particles_request_process_time(node.get_base(), 0.1)
		await _wait(3)
		for i in 24:
			var at := Transform3D(Basis(), Vector3((i % 6 - 2.5) * 0.6, -1.4 + (i / 6) * 0.1, 0.0))
			node.emit_particle(at, Vector3((i % 4 - 1.5) * 0.8, 3.5, 0.0), Color(0.4 + i * 0.025, 1.0 - i * 0.03, 0.5), Color(), GPUParticles3D.EMIT_FLAG_POSITION | GPUParticles3D.EMIT_FLAG_ROTATION_SCALE | GPUParticles3D.EMIT_FLAG_VELOCITY | GPUParticles3D.EMIT_FLAG_COLOR)
		await _wait(3)
		for i in 3:
			RenderingServer.particles_request_process_time(node.get_base(), 0.2)
			await _wait(3)
	elif case_name == "trails2d":
		# No way to step 2D particles without turning emitting on: stepped all at once, then stopped.
		nodes[0].preprocess = SHOT_TIME
		nodes[0].restart(true)
		nodes[0].speed_scale = 0.0
	else:
		nodes[0].preprocess = SHOT_TIME
		nodes[0].restart(true)
		nodes[0].speed_scale = 0.0
	await _wait(12)
	await RenderingServer.frame_post_draw
	_picture("a")
	_finish()


func _record() -> void:
	await _wait(5)
	for i in 45:
		await _wait(2)
		await RenderingServer.frame_post_draw
		_picture("%02d" % i)
	_finish()


func _process(_delta: float) -> void:
	frame += 1
	if mode == "count" and frame == 60 and OS.has_feature("web"):
		JavaScriptBridge.eval("window.__ready = true")
	if mode != "bench" or frame < 60:
		return
	var viewport := get_viewport().get_viewport_rid()
	if bench_frames == 0:
		bench_start = Time.get_ticks_usec()
	bench_frames += 1
	bench_cpu += RenderingServer.viewport_get_measured_render_time_cpu(viewport)
	bench_gpu += RenderingServer.viewport_get_measured_render_time_gpu(viewport)
	if bench_frames == 600:
		print("BENCH %s" % JSON.stringify({"case": case_name, "n": n, "frame_ms": (Time.get_ticks_usec() - bench_start) / 600000.0, "cpu_ms": bench_cpu / 600.0, "gpu_ms": bench_gpu / 600.0}))
		# On the web the page goes on: gl_perf/frame.mjs times its frames.
		if not OS.has_feature("web"):
			get_tree().quit()
