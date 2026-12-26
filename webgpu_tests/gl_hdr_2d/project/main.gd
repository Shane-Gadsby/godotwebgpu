# HDR 2D blends (board task 920): the same scene on every renderer, in cells of 160x120. run.sh and run_web.mjs compare
# the pictures with Forward+'s. Arguments after `++` (on the web, the query string): the mode and where to save.
#   2d        every kind of 2D blend
#   3d        a 3D scene with 2D over it
#   canvas    3D over a 2D background (Environment BG_CANVAS), with 2D over that
#   glow      2D brighter than white through the glow of an Environment with BG_CANVAS
#   3donly    3D with no 2D at all
#   in3d      an HDR 2D SubViewport on a 3D quad
extends Node

const CELL := Vector2(160, 120)

var mode := "2d"
var out := ""


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	if OS.has_feature("web"):
		var query := str(JavaScriptBridge.eval("location.search.slice(1)"))
		args = query.split("&", false)
	if args.size() > 0:
		mode = args[0]
	if args.size() > 1:
		out = args[1]
	if not OS.has_feature("web"):
		get_tree().create_timer(30.0).timeout.connect(get_tree().quit)
	match mode:
		"2d":
			_build_2d()
		"3d":
			_build_3d(Environment.BG_COLOR)
			_overlay()
		"canvas":
			var layer := CanvasLayer.new()
			layer.layer = -1
			add_child(layer)
			layer.add_child(_rect(Rect2(0, 0, 320, 480), Color(0.5, 0.2, 0.2)))
			layer.add_child(_rect(Rect2(160, 0, 320, 480), Color(0.2, 0.6, 0.9, 0.5)))
			_build_3d(Environment.BG_CANVAS)
			_overlay()
		"glow":
			# 2D brighter than white, through the glow of a 3D environment's 2D background.
			var layer := CanvasLayer.new()
			layer.layer = -1
			add_child(layer)
			layer.add_child(_rect(Rect2(0, 0, 640, 480), Color(0.15, 0.15, 0.2)))
			layer.add_child(_rect(Rect2(200, 180, 80, 80), Color(2.5, 1.2, 0.4)))
			layer.add_child(_rect(Rect2(380, 180, 60, 60), Color(0.4, 0.9, 2.0, 0.6)))
			_build_3d(Environment.BG_CANVAS, true)
		"3donly":
			_build_3d(Environment.BG_COLOR)
		"in3d":
			_build_in3d()
	for i in 12:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	if out != "":
		DisplayServer.screen_get_image(0).get_region(Rect2i(0, 0, 640, 480)).save_png(out)
	print("HDR done " + mode)
	if not OS.has_feature("web"):
		get_tree().quit()


# A soft-edged blob with a color gradient, in mid tones so that decoding shows.
func _texture(color: Color, size := 64) -> ImageTexture:
	var image := Image.create_empty(size, size, false, Image.FORMAT_RGBA8)
	for y in size:
		for x in size:
			var uv := Vector2(x + 0.5, y + 0.5) / size
			var c := color * (0.4 + 0.6 * uv.x)
			c.a = color.a * clampf((0.5 - (uv - Vector2(0.5, 0.5)).length()) * 4.0, 0.0, 1.0)
			image.set_pixel(x, y, c)
	return ImageTexture.create_from_image(image)


func _rect(rect: Rect2, color: Color) -> ColorRect:
	var node := ColorRect.new()
	node.position = rect.position
	node.size = rect.size
	node.color = color
	return node


func _sprite(parent: Node, at: Vector2, color: Color, blend := -1) -> Sprite2D:
	var sprite := Sprite2D.new()
	sprite.texture = _texture(color)
	sprite.position = at
	sprite.scale = Vector2(1.25, 1.25)
	if blend >= 0:
		var material := CanvasItemMaterial.new()
		material.blend_mode = blend
		sprite.material = material
	parent.add_child(sprite)
	return sprite


func _cell(index: int, background := Color(0.5, 0.5, 0.5)) -> Node2D:
	var node := Node2D.new()
	node.position = Vector2(index % 4, index / 4) * CELL
	add_child(node)
	var back := _rect(Rect2(Vector2(4, 4), CELL - Vector2(8, 8)), background)
	node.add_child(back)
	return node


func _shader(code: String) -> ShaderMaterial:
	var shader := Shader.new()
	shader.code = "shader_type canvas_item;\n" + code
	var material := ShaderMaterial.new()
	material.shader = shader
	return material


func _build_2d() -> void:
	# 0: two half-transparent sprites.
	var cell := _cell(0)
	_sprite(cell, Vector2(60, 60), Color(0.9, 0.2, 0.2, 0.5))
	_sprite(cell, Vector2(100, 60), Color(0.2, 0.9, 0.3, 0.5))

	# 1: additive.
	cell = _cell(1, Color(0.35, 0.35, 0.35))
	_sprite(cell, Vector2(60, 60), Color(0.6, 0.3, 0.3, 0.8), CanvasItemMaterial.BLEND_MODE_ADD)
	_sprite(cell, Vector2(100, 60), Color(0.3, 0.3, 0.7, 0.8), CanvasItemMaterial.BLEND_MODE_ADD)

	# 2: multiply and subtract.
	cell = _cell(2, Color(0.7, 0.6, 0.5))
	_sprite(cell, Vector2(50, 60), Color(0.5, 0.7, 0.9, 0.8), CanvasItemMaterial.BLEND_MODE_MUL)
	_sprite(cell, Vector2(110, 60), Color(0.4, 0.3, 0.2, 0.8), CanvasItemMaterial.BLEND_MODE_SUB)

	# 3: premultiplied alpha.
	cell = _cell(3)
	_sprite(cell, Vector2(80, 60), Color(0.4, 0.2, 0.5, 0.6), CanvasItemMaterial.BLEND_MODE_PREMULT_ALPHA)

	# 4: polygons, with vertex colors and with one color.
	cell = _cell(4)
	var polygon := Polygon2D.new()
	polygon.polygon = PackedVector2Array([Vector2(10, 10), Vector2(120, 20), Vector2(100, 100), Vector2(20, 90)])
	polygon.vertex_colors = PackedColorArray([Color(1, 0, 0, 0.7), Color(0, 1, 0, 0.7), Color(0, 0, 1, 0.7), Color(0.5, 0.5, 0.5, 0.7)])
	cell.add_child(polygon)
	polygon = Polygon2D.new()
	polygon.polygon = PackedVector2Array([Vector2(80, 30), Vector2(150, 30), Vector2(150, 90)])
	polygon.color = Color(0.8, 0.7, 0.2, 0.5)
	cell.add_child(polygon)

	# 5: draw calls, under a modulate.
	cell = _cell(5)
	var draw := Node2D.new()
	draw.modulate = Color(0.8, 0.8, 1.0, 0.8)
	draw.draw.connect(func() -> void:
		draw.draw_rect(Rect2(15, 15, 70, 50), Color(0.2, 0.3, 0.8, 0.6))
		draw.draw_primitive(PackedVector2Array([Vector2(50, 40), Vector2(140, 60), Vector2(60, 100)]),
				PackedColorArray([Color(1, 0.5, 0, 0.7), Color(0, 0.5, 1, 0.7), Color(0.5, 1, 0, 0.7)]), PackedVector2Array())
		draw.draw_line(Vector2(10, 100), Vector2(150, 20), Color(0.9, 0.9, 0.2, 0.5), 10.0)
		draw.draw_circle(Vector2(120, 80), 25.0, Color(0.6, 0.2, 0.6, 0.5)))
	cell.add_child(draw)

	# 6: a nine patch.
	cell = _cell(6)
	var patch := NinePatchRect.new()
	patch.texture = _texture(Color(0.3, 0.8, 0.8, 0.9))
	patch.patch_margin_left = 20
	patch.patch_margin_right = 20
	patch.patch_margin_top = 20
	patch.patch_margin_bottom = 20
	patch.position = Vector2(20, 20)
	patch.size = Vector2(120, 80)
	patch.self_modulate = Color(0.9, 0.7, 0.7, 0.7)
	cell.add_child(patch)

	# 7: a canvas group.
	cell = _cell(7)
	var group := CanvasGroup.new()
	group.self_modulate = Color(1, 1, 1, 0.5)
	cell.add_child(group)
	group.add_child(_rect(Rect2(20, 20, 80, 60), Color(0.9, 0.3, 0.1)))
	group.add_child(_rect(Rect2(60, 40, 80, 60), Color(0.1, 0.4, 0.9, 0.6)))

	# 8: a 2D light.
	cell = _cell(8, Color(0.4, 0.4, 0.4))
	for child in cell.get_children():
		child.light_mask = 2
	var lit := _sprite(cell, Vector2(70, 60), Color(0.6, 0.5, 0.3, 0.9))
	lit.light_mask = 2
	var light := PointLight2D.new()
	light.texture = _texture(Color(1, 1, 1, 1), 128)
	light.texture_scale = 0.9
	light.position = Vector2(90, 60)
	light.color = Color(0.5, 0.6, 0.9)
	light.energy = 0.9
	light.range_item_cull_mask = 2
	cell.add_child(light)

	# 9: a material: a source_color uniform, a source_color texture and TEXTURE, through a function.
	cell = _cell(9)
	var sprite := _sprite(cell, Vector2(80, 60), Color(0.8, 0.8, 0.8, 1.0))
	sprite.material = _shader("""
uniform vec4 tint : source_color;
uniform sampler2D other : source_color;
vec4 take(sampler2D from, vec2 at) { return texture(from, at); }
void fragment() {
	COLOR = mix(take(TEXTURE, UV), texture(other, UV), 0.5) * tint;
}
""")
	sprite.material.set_shader_parameter("tint", Color(0.8, 0.6, 0.5, 0.8))
	sprite.material.set_shader_parameter("other", _texture(Color(0.2, 0.5, 0.9, 1.0)))

	# 10: a screen texture read over two rectangles.
	cell = _cell(10)
	cell.add_child(_rect(Rect2(10, 10, 80, 100), Color(0.8, 0.2, 0.4, 0.8)))
	var copy := BackBufferCopy.new()
	copy.copy_mode = BackBufferCopy.COPY_MODE_VIEWPORT
	cell.add_child(copy)
	var reader := _rect(Rect2(40, 30, 100, 60), Color.WHITE)
	reader.material = _shader("uniform sampler2D screen : hint_screen_texture, filter_nearest;\nvoid fragment() { COLOR = vec4(texture(screen, SCREEN_UV).rgb * 0.5 + 0.1, 1.0); }")
	cell.add_child(reader)

	# 11: a multimesh with colors.
	cell = _cell(11)
	var multimesh := MultiMesh.new()
	var quad := QuadMesh.new()
	quad.size = Vector2(70, 70)
	multimesh.mesh = quad
	multimesh.use_colors = true
	multimesh.instance_count = 2
	multimesh.set_instance_transform_2d(0, Transform2D(0.0, Vector2(60, 60)))
	multimesh.set_instance_color(0, Color(0.9, 0.5, 0.2, 0.6))
	multimesh.set_instance_transform_2d(1, Transform2D(0.0, Vector2(100, 70)))
	multimesh.set_instance_color(1, Color(0.2, 0.5, 0.9, 0.6))
	var instances := MultiMeshInstance2D.new()
	instances.multimesh = multimesh
	cell.add_child(instances)

	# 12: an emission map.
	cell = _cell(12, Color(0.2, 0.2, 0.2))
	var canvas_texture := CanvasTexture.new()
	canvas_texture.diffuse_texture = _texture(Color(0.3, 0.3, 0.3, 1.0))
	canvas_texture.emission_texture = _texture(Color(0.5, 0.3, 0.1, 1.0))
	var emitting := Sprite2D.new()
	emitting.texture = canvas_texture
	emitting.position = Vector2(80, 60)
	cell.add_child(emitting)

	# 13 and 14: a viewport with and without HDR 2D.
	for hdr in [true, false]:
		cell = _cell(13 if hdr else 14)
		var viewport := _viewport(hdr, Vector2i(140, 100))
		cell.add_child(viewport)
		var shown := Sprite2D.new()
		shown.texture = viewport.get_texture()
		shown.centered = false
		shown.position = Vector2(10, 10)
		cell.add_child(shown)

	# 15: text.
	cell = _cell(15)
	var label := Label.new()
	label.text = "HDR 2D\nblends"
	label.position = Vector2(20, 20)
	label.add_theme_font_size_override("font_size", 34)
	label.add_theme_color_override("font_color", Color(0.9, 0.8, 0.3, 0.7))
	cell.add_child(label)


func _viewport(hdr: bool, size: Vector2i) -> SubViewport:
	var viewport := SubViewport.new()
	viewport.size = size
	viewport.use_hdr_2d = hdr
	viewport.transparent_bg = false
	viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	viewport.add_child(_rect(Rect2(Vector2.ZERO, Vector2(size)), Color(0.45, 0.45, 0.45)))
	var at := Vector2(size) / 2.0
	_sprite(viewport, at - Vector2(20, 0), Color(0.9, 0.2, 0.2, 0.5))
	_sprite(viewport, at + Vector2(20, 0), Color(0.2, 0.3, 0.9, 0.5))
	return viewport


# 2D over the 3D picture.
func _overlay() -> void:
	var layer := CanvasLayer.new()
	add_child(layer)
	_sprite(layer, Vector2(200, 200), Color(0.9, 0.2, 0.2, 0.5)).scale = Vector2(3, 3)
	_sprite(layer, Vector2(300, 220), Color(0.2, 0.9, 0.3, 0.5)).scale = Vector2(3, 3)
	layer.add_child(_rect(Rect2(380, 300, 200, 120), Color(0.1, 0.1, 0.1, 0.5)))


func _unshaded(color: Color) -> StandardMaterial3D:
	var material := StandardMaterial3D.new()
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.albedo_color = color
	return material


func _camera(environment: Environment) -> void:
	var camera := Camera3D.new()
	camera.position = Vector3(0, 0, 3)
	add_child(camera)
	# The viewport looks for a 2D background in the world's environment, not the camera's.
	var world := WorldEnvironment.new()
	world.environment = environment
	add_child(world)


func _build_3d(background: Environment.BGMode, glow := false) -> void:
	var environment := Environment.new()
	environment.glow_enabled = glow
	environment.background_mode = background
	environment.background_color = Color(0.25, 0.35, 0.45)
	environment.background_canvas_max_layer = 0
	_camera(environment)
	var box := MeshInstance3D.new()
	box.mesh = BoxMesh.new()
	box.material_override = _unshaded(Color(0.8, 0.6, 0.2))
	box.rotation = Vector3(0.5, 0.6, 0)
	add_child(box)


func _build_in3d() -> void:
	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.1, 0.1, 0.1)
	_camera(environment)
	for i in 2:
		var viewport := _viewport(i == 0, Vector2i(140, 100))
		add_child(viewport)
		var quad := MeshInstance3D.new()
		var mesh := QuadMesh.new()
		mesh.size = Vector2(1.4, 1.0)
		quad.mesh = mesh
		quad.position = Vector3(-0.8 + 1.6 * i, 0, 0)
		var material := _unshaded(Color.WHITE)
		material.albedo_texture = viewport.get_texture()
		material.texture_filter = BaseMaterial3D.TEXTURE_FILTER_NEAREST
		quad.material_override = material
		add_child(quad)
