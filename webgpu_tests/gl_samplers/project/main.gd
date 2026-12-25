extends Node

# One texture sampled two ways. On Forward+ and Mobile filter and repeat belong to the sampler; on OpenGL they are state
# of the texture unless the renderer binds sampler objects (task 859). Every check reads a pixel back.
#
# `-- count=2d|3d|both|single` instead draws a frame for counting GL calls and quits after 30 frames.

const SIZE := 64

var failures := 0
var checks := 0


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("count="):
			await _count(a.trim_prefix("count="))
			get_tree().quit()
			return
	await _run()
	print("GL_SAMPLERS %s: %d checks, %d failed" % ["FAIL" if failures else "PASS", checks, failures])
	get_tree().quit(1 if failures else 0)


# 2x2: red, green / blue, white.
func _checker() -> ImageTexture:
	var img := Image.create_empty(2, 2, false, Image.FORMAT_RGBA8)
	img.set_pixel(0, 0, Color(1, 0, 0))
	img.set_pixel(1, 0, Color(0, 1, 0))
	img.set_pixel(0, 1, Color(0, 0, 1))
	img.set_pixel(1, 1, Color(1, 1, 1))
	return ImageTexture.create_from_image(img)


# A 4x4 texture whose mip levels are red, green, blue.
func _mipped() -> ImageTexture:
	var data := PackedByteArray()
	for level: Array in [[16, Color(1, 0, 0)], [4, Color(0, 1, 0)], [1, Color(0, 0, 1)]]:
		for i: int in level[0]:
			var c: Color = level[1]
			data.append_array(PackedByteArray([c.r8, c.g8, c.b8, 255]))
	return ImageTexture.create_from_image(Image.create_from_data(4, 4, true, Image.FORMAT_RGBA8, data))


func _viewport(three_d: bool) -> SubViewport:
	var vp := SubViewport.new()
	vp.size = Vector2i(SIZE, SIZE)
	vp.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(vp)
	if three_d:
		vp.own_world_3d = true
		var cam := Camera3D.new()
		cam.projection = Camera3D.PROJECTION_ORTHOGONAL
		cam.size = 2.0
		cam.position.z = 2.0
		vp.add_child(cam)
	return vp


func _shader(code: String, params: Dictionary) -> ShaderMaterial:
	var mat := ShaderMaterial.new()
	mat.shader = Shader.new()
	mat.shader.code = code
	for k: String in params:
		mat.set_shader_parameter(k, params[k])
	return mat


func _rect(vp: SubViewport, rect: Rect2, mat: Material, tex: Texture2D = null) -> Control:
	var c: Control
	if tex:
		var t := TextureRect.new()
		t.texture = tex
		t.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
		c = t
	else:
		c = ColorRect.new()
	c.position = rect.position
	c.size = rect.size
	c.material = mat
	vp.add_child(c)
	return c


func _quad(vp: SubViewport, x: float, width: float, mat: Material) -> void:
	var m := MeshInstance3D.new()
	var q := QuadMesh.new()
	q.size = Vector2(width, 2.0)
	m.mesh = q
	m.material_override = mat
	m.position.x = x
	vp.add_child(m)


func _frames(n: int) -> void:
	for i in n:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw


func _check(what: String, got: Color, want: Color) -> void:
	checks += 1
	if absf(got.r - want.r) > 0.08 or absf(got.g - want.g) > 0.08 or absf(got.b - want.b) > 0.08:
		failures += 1
		print("  FAIL %s: got (%.2f %.2f %.2f), want (%.2f %.2f %.2f)" % [what, got.r, got.g, got.b, want.r, want.g, want.b])


# Sampled at UV (0.45, 0.25): nearest is the red texel, linear is 60% red, 40% green.
func _is_nearest(what: String, c: Color) -> void:
	_check(what + " nearest", c, Color(1, 0, 0))


func _is_linear(what: String, c: Color) -> void:
	checks += 1
	if not (c.r > 0.3 and c.r < 0.9 and c.g > 0.2 and c.g < 0.8 and c.b < 0.1):
		failures += 1
		print("  FAIL %s linear: got (%.2f %.2f %.2f), want a red and green mix" % [what, c.r, c.g, c.b])


const TWO_FILTERS := """
uniform sampler2D a : filter_nearest, repeat_disable;
uniform sampler2D b : filter_linear, repeat_disable;
"""

# UV.x 1.25: repeating wraps to the left (red) texel, clamping stays on the right (green) one.
const TWO_REPEATS := """
uniform sampler2D a : filter_nearest, repeat_enable;
uniform sampler2D b : filter_nearest, repeat_disable;
"""

const TWO_MIPS := """
uniform sampler2D a : filter_nearest, repeat_disable;
uniform sampler2D b : filter_nearest_mipmap, repeat_disable;
"""


func _run() -> void:
	var tex := _checker()
	var mips := _mipped()
	var split := "COLOR = UV.x < 0.5 ? textureLod(a, %s, %s) : textureLod(b, %s, %s);"
	var split_3d := "ALBEDO = UV.x < 0.5 ? textureLod(a, %s, %s).rgb : textureLod(b, %s, %s).rgb;"
	var cases := [
		["filter", TWO_FILTERS, "vec2(0.45, 0.25)", "0.0", tex],
		["repeat", TWO_REPEATS, "vec2(1.25, 0.25)", "0.0", tex],
		["mipmap", TWO_MIPS, "vec2(0.5)", "1.0", mips],
	]
	var views := {}
	for c: Array in cases:
		var body: Array = [c[2], c[3], c[2], c[3]]
		var vp2 := _viewport(false)
		_rect(vp2, Rect2(0, 0, SIZE, SIZE), _shader("shader_type canvas_item;" + c[1] + "void fragment() { " + split % body + " }", { "a": c[4], "b": c[4] }))
		var vp3 := _viewport(true)
		_quad(vp3, 0.0, 2.0, _shader("shader_type spatial;\nrender_mode unshaded;" + c[1] + "void fragment() { " + split_3d % body + " }", { "a": c[4], "b": c[4] }))
		views[c[0]] = [vp2, vp3]

	# A batch's own texture, linear, read through a uniform as nearest too (task 825), with a second batch of it after.
	var own := _viewport(false)
	var peek := "shader_type canvas_item;\nuniform sampler2D s : filter_nearest, repeat_disable;\nvoid fragment() { COLOR = UV.y < 0.5 ? texture(TEXTURE, vec2(0.45, 0.25)) : texture(s, vec2(0.45, 0.25)); }"
	var mat := _shader(peek, { "s": tex })
	_rect(own, Rect2(0, 0, 32, 64), mat, tex)
	_rect(own, Rect2(32, 0, 32, 64), mat, tex)

	# Two materials that disagree, drawn in turn, then the texture drawn plainly with the canvas default (linear).
	var turns := _viewport(false)
	var one := "shader_type canvas_item;\nuniform sampler2D s : filter_%s, repeat_disable;\nvoid fragment() { COLOR = texture(s, vec2(0.45, 0.25)); }"
	var near := _shader(one % "nearest", { "s": tex })
	var lin := _shader(one % "linear", { "s": tex })
	_rect(turns, Rect2(0, 0, 16, 64), near)
	_rect(turns, Rect2(16, 0, 16, 64), lin)
	_rect(turns, Rect2(32, 0, 16, 64), near)
	_rect(turns, Rect2(48, 0, 16, 64), null, tex).texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST

	for frame in 2: # Twice: the second frame starts with the state the first one left.
		await _frames(4)
		for name: String in views:
			for d in 2:
				var img: Image = views[name][d].get_texture().get_image()
				var left := img.get_pixel(16, 32)
				var right := img.get_pixel(48, 32)
				var what := "%s %s frame %d" % [name, ["2D", "3D"][d], frame]
				if name == "filter":
					_is_nearest(what, left)
					_is_linear(what, right)
				elif name == "repeat":
					_check(what + " repeating", left, Color(1, 0, 0))
					_check(what + " clamped", right, Color(0, 1, 0))
				else:
					_check(what + " without mipmaps", left, Color(1, 0, 0))
					_check(what + " with mipmaps", right, Color(0, 1, 0))
		var o := own.get_texture().get_image()
		for x: int in [16, 48]:
			_is_linear("own texture, batch %d frame %d" % [x / 32, frame], o.get_pixel(x, 16))
			_is_nearest("uniform of own texture, batch %d frame %d" % [x / 32, frame], o.get_pixel(x, 48))
		var t := turns.get_texture().get_image()
		_is_nearest("turns first frame %d" % frame, t.get_pixel(8, 32))
		_is_linear("turns second frame %d" % frame, t.get_pixel(24, 32))
		_is_nearest("turns third frame %d" % frame, t.get_pixel(40, 32))


func _count(mode: String) -> void:
	var tex := _checker()
	var one_2d := "shader_type canvas_item;\nuniform sampler2D s : filter_%s, repeat_disable;\nvoid fragment() { COLOR = texture(s, UV); }"
	var one_3d := "shader_type spatial;\nrender_mode unshaded;\nuniform sampler2D s : filter_%s, repeat_disable;\nvoid fragment() { ALBEDO = texture(s, UV).rgb; }"
	if mode == "2d" or mode == "both":
		var vp := _viewport(false)
		var mats := [_shader(one_2d % "nearest", { "s": tex }), _shader(one_2d % "linear", { "s": tex })]
		for i in 20:
			_rect(vp, Rect2(i * 3, 0, 3, 64), mats[i % 2])
	if mode == "3d" or mode == "both":
		var vp := _viewport(true)
		var mats := [_shader(one_3d % "nearest", { "s": tex }), _shader(one_3d % "linear", { "s": tex })]
		for i in 20:
			_quad(vp, -0.95 + i * 0.1, 0.1, mats[i % 2])
	if mode == "single":
		var vp := _viewport(false)
		for i in 20:
			_rect(vp, Rect2(i * 3, 0, 3, 64), null, tex)
	await _frames(30)
