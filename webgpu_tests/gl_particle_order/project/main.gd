# Particle draw order and camera alignment. The page's query (or the Q variable) picks:
#   mode=count&order=depth|reverse|index&n=200&amount=64   n systems stepping every frame, for the WebGL call counts.
#   mode=shot&case=depth|reverse|reverse2d|align|cams|turning still particles whose colour depends on the draw order. Pictures
#                                                          "a" (at rest), "snap" (the first frame after the camera jumped)
#                                                          and "turn" (some frames later) go to window.__shots, or SHOTDIR.
#   mode=frames&case=...                                   every frame of the camera going once round, for the look videos.
#   mode=bench&order=...&n=...&amount=...                  render CPU time, printed as BENCH {...}.
extends Node

var query := {}
var mode := "count"
var order := "depth"
var case_name := "depth"
var n := 1
var amount := 64
var camera: Camera3D
var camera2: Camera3D
var bench_frames := 0
var bench_cpu := 0.0
var bench_gpu := 0.0
var bench_start := 0
var frame := 0

const ORDERS := {"index": GPUParticles3D.DRAW_ORDER_INDEX, "depth": GPUParticles3D.DRAW_ORDER_VIEW_DEPTH,
		"reverse": GPUParticles3D.DRAW_ORDER_REVERSE_LIFETIME}

# Where each particle is and what colour it is depends only on its index, so every renderer makes the same scene.
const PLACE := """
shader_type particles;

void start() {
	float i = float(INDEX);
	vec3 at = (fract(vec3(i * 0.7548777, i * 0.5698403, i * 0.3247180)) - 0.5) * vec3(3.2, 2.2, 3.2);
	TRANSFORM = mat4(1.0);
	TRANSFORM[3].xyz = at;
	TRANSFORM = EMISSION_TRANSFORM * TRANSFORM;
	VELOCITY = vec3(0.0);
	COLOR = vec4(fract(vec3(i * 0.6180340, i * 0.2317 + 0.3, i * 0.1370 + 0.6)), 1.0);
	%s
}

void process() {
	%s
}
"""

const PLACE_2D := """
shader_type particles;

void start() {
	float i = float(INDEX);
	TRANSFORM = mat4(1.0);
	TRANSFORM[3].xy = (fract(vec2(i * 0.7548777, i * 0.5698403)) - 0.5) * vec2(420.0, 220.0);
	TRANSFORM = EMISSION_TRANSFORM * TRANSFORM;
	VELOCITY = vec3(0.0);
	COLOR = vec4(fract(vec3(i * 0.6180340, i * 0.2317 + 0.3, i * 0.1370 + 0.6)), 1.0);
}

void process() {
}
"""


func _ready() -> void:
	var search := str(JavaScriptBridge.eval("location.search")) if OS.has_feature("web") else OS.get_environment("Q")
	for part in search.trim_prefix("?").split("&", false):
		query[part.get_slice("=", 0)] = part.get_slice("=", 1)
	mode = query.get("mode", mode)
	order = query.get("order", order)
	case_name = query.get("case", case_name)
	n = int(query.get("n", str(n)))
	amount = int(query.get("amount", str(amount)))
	if mode == "bench" and not OS.has_feature("web"):
		DisplayServer.window_set_vsync_mode(DisplayServer.VSYNC_DISABLED)
		Engine.max_fps = 0
		RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)
	camera = _camera(self)
	_orbit(camera, 0.0)
	match mode:
		"shot", "frames":
			_build_case()
			if mode == "shot":
				_shoot()
			else:
				_record()
		_:
			_fill()


func _camera(parent: Node) -> Camera3D:
	var out := Camera3D.new()
	parent.add_child(out)
	out.current = true
	return out


func _orbit(target: Camera3D, degrees: float) -> void:
	var yaw := deg_to_rad(degrees)
	target.position = Vector3(sin(yaw) * 5.5, 1.5, cos(yaw) * 5.5)
	target.look_at(Vector3.ZERO)


func _material(billboard: bool) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	material.vertex_color_use_as_albedo = true
	material.vertex_color_is_srgb = true
	# Opaque, but in the transparent pass: the last drawn wins, and blending in another colour space changes nothing.
	material.albedo_color = Color.WHITE
	material.cull_mode = BaseMaterial3D.CULL_DISABLED
	if billboard:
		material.billboard_mode = BaseMaterial3D.BILLBOARD_PARTICLES
		material.billboard_keep_scale = true
	return material


func _still_particles(count: int, draw_order: int, billboard: bool, userdata := false) -> GPUParticles3D:
	var mesh := QuadMesh.new()
	mesh.size = Vector2(0.45, 0.45)
	mesh.material = _material(billboard)
	var shader := Shader.new()
	shader.code = PLACE % (["USERDATA1 = COLOR;", "COLOR = USERDATA1;"] if userdata else ["", ""])
	var process := ShaderMaterial.new()
	process.shader = shader
	var node := GPUParticles3D.new()
	node.process_material = process
	node.draw_pass_1 = mesh
	node.amount = count
	node.draw_order = draw_order
	node.lifetime = 20.0
	node.use_fixed_seed = true
	node.seed = 7
	node.interpolate = false
	node.visibility_aabb = AABB(Vector3(-10, -10, -10), Vector3(20, 20, 20))
	node.fixed_fps = 10
	# One lifetime and three quarters of steps, then none: the newest particle is then three quarters along the buffer.
	node.preprocess = 35.0
	node.speed_scale = 0.0
	node.explosiveness = 0.0
	return node


func _build_case() -> void:
	match case_name:
		"depth":
			var node := _still_particles(400, GPUParticles3D.DRAW_ORDER_VIEW_DEPTH, true)
			node.rotation_degrees = Vector3(0, 35, 10)
			add_child(node)
		"reverse":
			add_child(_still_particles(400, GPUParticles3D.DRAW_ORDER_REVERSE_LIFETIME, true, true))
		"reverse2d":
			var shader := Shader.new()
			shader.code = PLACE_2D
			var process := ShaderMaterial.new()
			process.shader = shader
			var node := GPUParticles2D.new()
			node.process_material = process
			var image := Image.create_empty(32, 32, false, Image.FORMAT_RGBA8)
			image.fill(Color.WHITE)
			node.texture = ImageTexture.create_from_image(image)
			node.amount = 300
			node.draw_order = GPUParticles2D.DRAW_ORDER_REVERSE_LIFETIME
			node.lifetime = 20.0
			node.use_fixed_seed = true
			node.seed = 7
			node.interpolate = false
			node.visibility_rect = Rect2(-320, -180, 640, 360)
			node.position = Vector2(320, 180)
			node.fixed_fps = 10
			node.preprocess = 35.0
			node.speed_scale = 0.0
			add_child(node)
		"align", "cams", "turning":
			var node := _still_particles(120, GPUParticles3D.DRAW_ORDER_INDEX if case_name == "align" else GPUParticles3D.DRAW_ORDER_VIEW_DEPTH, false)
			node.transform_align = GPUParticles3D.TRANSFORM_ALIGN_Z_BILLBOARD
			add_child(node)
			if case_name == "cams":
				var sub := SubViewport.new()
				sub.size = Vector2i(256, 144)
				sub.render_target_update_mode = SubViewport.UPDATE_ALWAYS
				add_child(sub)
				camera2 = _camera(sub)
				_orbit(camera2, 100.0)
				var view := TextureRect.new()
				view.texture = sub.get_texture()
				view.position = Vector2(8, 8)
				add_child(view)


func _picture(name: String) -> void:
	var image := get_viewport().get_texture().get_image()
	if OS.has_feature("web"):
		JavaScriptBridge.eval("(window.__shots ||= {})['%s'] = '%s'" % [name, Marshalls.raw_to_base64(image.save_png_to_buffer())])
	else:
		image.save_png(OS.get_environment("SHOTDIR").path_join("%s_%s.png" % [case_name, name]))


func _shoot() -> void:
	for i in 30:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	_picture("a")
	if case_name == "turning":
		# Pictures taken while the camera turns every frame: what is drawn must follow this frame's camera.
		for i in 12:
			await get_tree().process_frame
			_orbit(camera, (i + 1) * 9.0)
			if i == 5 or i == 11:
				await RenderingServer.frame_post_draw
				_picture("turning%d" % i)
		if OS.has_feature("web"):
			JavaScriptBridge.eval("window.__ready = true")
		else:
			get_tree().quit()
		return
	await get_tree().process_frame
	_orbit(camera, 115.0)
	await RenderingServer.frame_post_draw
	_picture("snap")
	for i in 10:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	_picture("turn")
	if OS.has_feature("web"):
		JavaScriptBridge.eval("window.__ready = true")
	else:
		get_tree().quit()


# Once round, a picture of every frame: the same frames from every renderer, for the look videos.
func _record() -> void:
	for i in 30:
		await get_tree().process_frame
	for i in 180:
		await get_tree().process_frame
		_orbit(camera, i * 2.0)
		await RenderingServer.frame_post_draw
		_picture("%03d" % i)
	if OS.has_feature("web"):
		JavaScriptBridge.eval("window.__ready = true")
	else:
		get_tree().quit()


func _fill() -> void:
	var mesh := QuadMesh.new()
	mesh.size = Vector2(0.05, 0.05)
	mesh.material = _material(true)
	var side := ceili(sqrt(float(n)))
	for i in n:
		var node := GPUParticles3D.new()
		var process := ParticleProcessMaterial.new()
		process.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_SPHERE
		process.emission_sphere_radius = 0.5
		node.process_material = process
		node.draw_pass_1 = mesh
		node.amount = amount
		node.draw_order = ORDERS[order]
		node.lifetime = 2.0
		node.visibility_aabb = AABB(Vector3(-10, -10, -10), Vector3(20, 20, 20))
		node.position = Vector3((i % side) - (side - 1) * 0.5, 0.0, (i / side) - (side - 1) * 0.5) * (4.0 / side)
		add_child(node)


func _process(_delta: float) -> void:
	frame += 1
	if mode == "count" and frame == 60 and OS.has_feature("web"):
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
