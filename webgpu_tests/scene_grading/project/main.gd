extends Node3D
## Draws a chart of known scene-linear colours over the whole view and grades it with one case after another from
## cases.json (written by ../model.py, which also checks what comes out). Every setting goes through Object.set(), so an
## editor without scene grading runs the same cases (for the bit-exactness comparison with the build before the change).
##
## Native: -- --out=<file> [--no-grade] writes every case's frame as RGBA 32 bit floats, one after another.
## Web: the page sets window.sgCase to a case index; window.sgShown follows once that case is on screen.

const SHADER := """
shader_type spatial;
render_mode unshaded, fog_disabled, depth_test_disabled, cull_disabled;
uniform sampler2D chart : filter_nearest, repeat_disable;
void vertex() {
	POSITION = vec4(VERTEX.xy, 1.0, 1.0);
}
void fragment() {
	ALBEDO = texture(chart, SCREEN_UV).rgb;
}
"""

var env := Environment.new()
var data: Dictionary
var no_grade := false
var out_file := ""
var shown := -1
var wanted := -1
var frames := 0


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			out_file = a.substr(6)
		elif a == "--no-grade":
			no_grade = true
	data = JSON.parse_string(FileAccess.get_file_as_string("res://cases.json"))
	var columns: int = data.columns
	var colours: Array = data.colours
	# Compatibility decodes ALBEDO with its sRGB approximation, so it is given the value that decodes to the colour.
	var encoded := RenderingServer.get_current_rendering_method() == "gl_compatibility"
	var image := Image.create_empty(columns, colours.size() / columns, false, Image.FORMAT_RGBAF if encoded else Image.FORMAT_RGBAH)
	for i in colours.size():
		var c: Array = colours[i]
		if encoded:
			c = [_encode(c[0]), _encode(c[1]), _encode(c[2])]
		image.set_pixel(i % columns, i / columns, Color(c[0], c[1], c[2]))
	var material := ShaderMaterial.new()
	material.shader = Shader.new()
	material.shader.code = SHADER
	material.set_shader_parameter("chart", ImageTexture.create_from_image(image))
	var quad := QuadMesh.new()
	quad.size = Vector2(2, 2)
	quad.material = material
	var mesh := MeshInstance3D.new()
	mesh.mesh = quad
	mesh.extra_cull_margin = 16384.0
	add_child(mesh)
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color.BLACK
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 0, 1)
	cam.current = true
	add_child(cam)
	if not OS.has_feature("web"):
		get_viewport().use_hdr_2d = true
		_run()


# The inverse of drivers/gles3/shaders/srgb_inc.glsl's srgb_to_linear(), by bisection.
func _encode(linear: float) -> float:
	var low := 0.0
	var high := 64.0
	for i in 60:
		var e := (low + high) * 0.5
		var decoded := e * maxf(e * (e * 0.305306011 + 0.682171111) + 0.012522878, maxf(e * 0.63 + 0.039, 0.081))
		if decoded < linear:
			low = e
		else:
			high = e
	return low


func _apply(settings: Dictionary) -> void:
	for key: String in data.defaults:
		var value: Variant = settings.get(key, data.defaults[key])
		if no_grade and key.begins_with("scene_grading_"):
			value = data.defaults[key]
		if value is Array:
			value = Vector3(value[0], value[1], value[2]) if key.ends_with("offset") else Color(value[0], value[1], value[2])
		elif key in ["tonemap_mode", "tonemap_custom_working_space"]:
			value = int(value)
		env.set(key, value)


func _run() -> void:
	var out := FileAccess.open(out_file, FileAccess.WRITE)
	for case: Dictionary in data.cases:
		_apply(case.settings)
		for i in 4:
			await RenderingServer.frame_post_draw
		var img := get_viewport().get_texture().get_image()
		img.convert(Image.FORMAT_RGBAF)
		out.store_32(img.get_width())
		out.store_32(img.get_height())
		out.store_buffer(img.get_data())
	out.close()
	print("SG DONE cases=%d" % data.cases.size())
	get_tree().quit()


func _process(_delta: float) -> void:
	if not OS.has_feature("web"):
		return
	var asked: Variant = JavaScriptBridge.eval("window.sgCase === undefined ? -1 : window.sgCase", true)
	if int(asked) != wanted:
		wanted = int(asked)
		frames = 0
		if wanted >= 0:
			_apply(data.cases[wanted].settings)
	elif wanted >= 0 and shown != wanted:
		frames += 1
		if frames >= 6:
			shown = wanted
			JavaScriptBridge.eval("window.sgShown = %d" % shown, true)
