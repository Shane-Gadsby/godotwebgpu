# Compatibility material and global shader parameters (board task 858).
# Default: change parameters one at a time and read the pixels back. "--memory": print the memory with the project's buffer_size.
# "--bench [--drawn] [--idle]": 1,000 materials, one parameter of each set every frame. On the web the upload phases are
# published to window.glPhase for run_web.mjs, which counts the bytes.
extends Node

const SHADER := """shader_type canvas_item;
global uniform float g_level;
uniform float f = 0.2;
uniform vec3 v3 = vec3(0.0, 0.2, 0.0);
uniform vec4 v4 = vec4(0.0, 0.0, 0.2, 1.0);
uniform int i = 0;
uniform bool b = false;
uniform mat3 m3 = mat3(1.0);
uniform float arr[3];
uniform sampler2D tex : filter_nearest;
uniform int mode = 0;
void fragment() {
	vec3 c = vec3(0.0);
	if (mode == 0) {
		c = vec3(f, v3.y, v4.b);
	} else if (mode == 1) {
		c = vec3(float(i) / 255.0, b ? 1.0 : 0.0, m3[2][1]);
	} else if (mode == 2) {
		c = vec3(arr[0], arr[1], arr[2]);
	} else {
		c = vec3(g_level, f, texture(tex, vec2(0.5)).b);
	}
	COLOR = vec4(c, 1.0);
}
"""

var failed := 0
var rects: Array[ColorRect] = []


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	if OS.has_feature("web") and str(JavaScriptBridge.eval("location.search")).contains("bytes"):
		await _bytes()
	elif "--memory" in args:
		await _frames(3)
		print("GLMAT memory static=%d texture=%d" % [OS.get_static_memory_usage(), RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED)])
		get_tree().quit()
	elif "--bench" in args:
		await _bench("--drawn" in args, "--idle" in args)
		get_tree().quit()
	else:
		await _pixels()
		await _instances()
		await _many_globals()
		print("GLMAT done, %d failed" % failed)
		if not OS.has_feature("web"):
			get_tree().quit(1 if failed else 0)


func _frames(n: int) -> void:
	for x in n:
		await get_tree().process_frame


func _rect(mat: Material, at: Vector2, size := Vector2(40, 40)) -> ColorRect:
	var r := ColorRect.new()
	r.material = mat
	r.position = at
	r.size = size
	add_child(r)
	return r


func _solid(c: Color) -> ImageTexture:
	var img := Image.create(2, 2, false, Image.FORMAT_RGBA8)
	img.fill(c)
	return ImageTexture.create_from_image(img)


func _check(name: String, at: Vector2, want: Color) -> void:
	await _frames(2)
	await RenderingServer.frame_post_draw
	var got := get_viewport().get_texture().get_image().get_pixelv(Vector2i(at) + Vector2i(20, 20))
	var ok := absf(got.r - want.r) < 0.02 and absf(got.g - want.g) < 0.02 and absf(got.b - want.b) < 0.02
	failed += 0 if ok else 1
	print("GLMAT %s %s got %.2f %.2f %.2f want %.2f %.2f %.2f" % [name, "PASS" if ok else "FAIL", got.r, got.g, got.b, want.r, want.g, want.b])


func _pixels() -> void:
	var shader := Shader.new()
	shader.code = SHADER
	var mats: Array[ShaderMaterial] = []
	for x in 4:
		var m := ShaderMaterial.new()
		m.shader = shader
		m.set_shader_parameter("mode", x)
		m.set_shader_parameter("tex", _solid(Color(0, 0, 0.2)))
		mats.append(m)
		_rect(m, Vector2(50 * x, 0))
	var a := Vector2(0, 0)
	await _check("defaults", a, Color(0.2, 0.2, 0.2))
	mats[0].set_shader_parameter("f", 0.6)
	await _check("float alone", a, Color(0.6, 0.2, 0.2))
	mats[0].set_shader_parameter("v3", Vector3(0, 0.8, 0))
	await _check("vec3 alone", a, Color(0.6, 0.8, 0.2))
	mats[0].set_shader_parameter("v4", Color(0, 0, 0.4, 1))
	await _check("vec4 alone", a, Color(0.6, 0.8, 0.4))
	mats[0].set_shader_parameter("f", 1.0)
	mats[0].set_shader_parameter("v4", Color(0, 0, 1, 1))
	await _check("two in one frame", a, Color(1, 0.8, 1))
	mats[0].set_shader_parameter("f", null)
	await _check("removed, back to the default", a, Color(0.2, 0.8, 1))
	mats[0].set_shader_parameter("not_a_uniform", 1.0)
	mats[0].set_shader_parameter("v3", Vector3(0, 0.8, 0))
	await _check("unknown name and the same value again", a, Color(0.2, 0.8, 1))
	var b := Vector2(50, 0)
	await _check("int bool mat3 defaults", b, Color(0, 0, 0))
	mats[1].set_shader_parameter("i", 102)
	await _check("int alone", b, Color(0.4, 0, 0))
	mats[1].set_shader_parameter("b", true)
	await _check("bool alone", b, Color(0.4, 1, 0))
	mats[1].set_shader_parameter("m3", Basis(Vector3(1, 0, 0), Vector3(0, 1, 0), Vector3(0, 0.6, 1)))
	await _check("mat3 alone", b, Color(0.4, 1, 0.6))
	var c := Vector2(100, 0)
	mats[2].set_shader_parameter("arr", PackedFloat32Array([0.2, 0.4, 0.6]))
	await _check("array", c, Color(0.2, 0.4, 0.6))
	var d := Vector2(150, 0)
	await _check("global and texture", d, Color(0.25, 0.2, 0.2))
	RenderingServer.global_shader_parameter_set("g_level", 0.75)
	mats[3].set_shader_parameter("f", 0.6)
	await _check("global and local in one frame", d, Color(0.75, 0.6, 0.2))
	mats[3].set_shader_parameter("tex", _solid(Color(0, 0, 0.8)))
	mats[3].set_shader_parameter("f", 0.4)
	await _check("texture and local in one frame", d, Color(0.75, 0.4, 0.8))
	# A new shader on a material with a pending single change.
	var other := Shader.new()
	other.code = "shader_type canvas_item;\nuniform float f = 0.0;\nvoid fragment() { COLOR = vec4(0.0, f, 0.0, 1.0); }\n"
	mats[3].set_shader_parameter("f", 1.0)
	mats[3].shader = other
	await _check("shader swapped with a change pending", d, Color(0, 1, 0))
	for x in get_children():
		x.queue_free()


# 300 instances with an instance uniform take 4,800 global slots, so the storage has to grow past its first 1,024.
func _instances() -> void:
	var shader := Shader.new()
	shader.code = "shader_type spatial;\nrender_mode unshaded;\ninstance uniform vec3 tint = vec3(1.0, 1.0, 1.0);\nvoid fragment() { ALBEDO = tint; }\n"
	var mat := ShaderMaterial.new()
	mat.shader = shader
	var cam := Camera3D.new()
	cam.projection = Camera3D.PROJECTION_ORTHOGONAL
	cam.size = 360
	cam.position = Vector3(0, 0, 10)
	add_child(cam)
	var quad := QuadMesh.new()
	quad.size = Vector2(16, 16)
	var list: Array[MeshInstance3D] = []
	for n in 300:
		var mi := MeshInstance3D.new()
		mi.mesh = quad
		mi.material_override = mat
		mi.position = Vector3(-320 + 20 * (n % 30) + 10, 180 - 20 * (n / 30) - 10, 0)
		add_child(mi)
		mi.set_instance_shader_parameter("tint", Color(1, 0, 0) if n % 2 == 0 else Color(0, 1, 0))
		list.append(mi)
	for n: int in [0, 1, 63, 64, 150, 299]:
		var at := Vector2(20 * (n % 30) + 10 - 20, 20 * (n / 30) + 10 - 20)
		var t := Color(1, 0, 0) if n % 2 == 0 else Color(0, 1, 0)
		await _check("instance %d" % n, at, t)
	list[299].set_instance_shader_parameter("tint", Color(0, 0, 1))
	await _check("instance 299 changed", Vector2(20 * 29 - 10, 20 * 9 - 10), Color(0, 0, 1))
	for x in get_children():
		x.queue_free()
	await _frames(2)


# 1,500 more global parameters, the last of them used by a shader.
func _many_globals() -> void:
	for n in 1500:
		RenderingServer.global_shader_parameter_add("many_%d" % n, RenderingServer.GLOBAL_VAR_TYPE_COLOR, Color(0, 0, 0))
	var shader := Shader.new()
	shader.code = "shader_type canvas_item;\nglobal uniform vec4 many_1499;\nglobal uniform float g_level;\nvoid fragment() { COLOR = vec4(many_1499.rg, g_level, 1.0); }\n"
	var mat := ShaderMaterial.new()
	mat.shader = shader
	_rect(mat, Vector2.ZERO)
	RenderingServer.global_shader_parameter_set("many_1499", Color(0.4, 0.6, 0))
	await _check("global past the first 1,024 slots", Vector2.ZERO, Color(0.4, 0.6, 0.75))
	RenderingServer.global_shader_parameter_set("many_1499", Color(0.8, 0.2, 0))
	await _check("and changed again", Vector2.ZERO, Color(0.8, 0.2, 0.75))


const BENCH_SHADER := """shader_type canvas_item;
uniform float flash = 0.0;
uniform vec4 c1 : source_color = vec4(0.1);
uniform vec4 c2 : source_color = vec4(0.1);
uniform vec4 c3 : source_color = vec4(0.1);
uniform vec4 c4 : source_color = vec4(0.1);
uniform mat4 m = mat4(1.0);
uniform vec2 offset = vec2(0.0);
uniform float dissolve = 0.0;
void fragment() {
	COLOR = vec4((c1 + c2 + c3 + c4 + m[0]).rgb + vec3(flash, offset.x, dissolve), 1.0);
}
"""


func _bench_materials(drawn: bool) -> Array[ShaderMaterial]:
	var shader := Shader.new()
	shader.code = BENCH_SHADER
	var mats: Array[ShaderMaterial] = []
	for n in 1000:
		var m := ShaderMaterial.new()
		m.shader = shader
		mats.append(m)
		if drawn:
			_rect(m, Vector2(16 * (n % 40), 14 * (n / 40)), Vector2(12, 12))
	return mats


func _bench(drawn: bool, idle: bool) -> void:
	var mats := _bench_materials(drawn)
	await _frames(60)
	var setup := 0.0
	var start := Time.get_ticks_usec()
	const N := 1500
	for x in N:
		if not idle:
			var v := float(x % 100) / 100.0
			for m in mats:
				m.set_shader_parameter(&"flash", v)
		await get_tree().process_frame
		setup += RenderingServer.get_frame_setup_time_cpu()
	print("GLMATBENCH frame_us=%.2f setup_ms=%.4f" % [float(Time.get_ticks_usec() - start) / N, setup / N])


func _bytes() -> void:
	var mats := _bench_materials(true)
	await _frames(30)
	for phase: String in ["idle", "change"]:
		JavaScriptBridge.eval("window.glPhase = '%s'" % phase)
		for x in 60:
			if phase == "change":
				for m in mats:
					m.set_shader_parameter(&"flash", float(x % 50 + 1) / 100.0)
			await get_tree().process_frame
		JavaScriptBridge.eval("window.glPhase = ''")
		await _frames(5)
	print("GLMAT bytes done")
