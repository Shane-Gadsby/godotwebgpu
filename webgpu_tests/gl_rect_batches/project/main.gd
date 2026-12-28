# Scenes picked by the page's query (or `-- key=value` on the command line):
#   sprites n=<N> [group=<G>] [mip]  N sprites in 4 textures, the texture changing every G sprites (default 1). They share
#                              batches (task 916); with `mip` their filter has mipmaps, which keeps each in a batch of its own.
#   mix                        see `_build_mix()`.
#   sprites ... move          the sprites move every frame, so that the canvas is recorded and not replayed (task 917).
#   fill=<N>                   N large overlapping sprites, 8 textures in turn: the cost per pixel of picking a texture.
#   text                       60 labels.
#   panels                     300 rounded StyleBoxFlat panels (polygons).
#   ui                         150 panels with a label each: polygon and rect batches in turn.
#   cases [split]              rects, nine-patches, primitives, meshes, multimeshes, polygons and text, lit, clipped and with
#                              materials. With `split` neighbouring rects use two copies of the same texture, so each is a batch
#                              of its own: the two pictures must be identical.
#   mats=<N> [big]             N sprites, each its own batch, with 4 materials in turn (two have a texture of their own). The
#                              shaders read the normal and specular maps, so a map's unit holding anything else shows. With
#                              `big` every eighth sprite has a material with enough textures to reach those units.
# `shot=<path>` saves the picture and quits (native). `measure` (web) times 600 frames and leaves them in
# `window.BENCH_RESULT`.
extends Node2D

var frames := 0
var split := false
var textures: Array[ImageTexture] = []
var keep: Array[Resource] = []
var shot := ""
var measure := false
var move := false
var cpu_ms: Array[float] = []
var gpu_ms: Array[float] = []
var frame_usec := 0


func _ready() -> void:
	var query := {}
	var args := OS.get_cmdline_user_args()
	if OS.has_feature("web"):
		args = PackedStringArray(str(JavaScriptBridge.eval("location.search.slice(1)")).split("&", false))
	for a in args:
		var kv := a.split("=")
		query[kv[0]] = kv[1] if kv.size() > 1 else "1"
	shot = query.get("shot", "")

	measure = query.has("measure")
	move = query.has("move")
	if measure:
		RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)

	for i in 4:
		textures.push_back(_make_texture(Color.from_hsv(i * 0.23, 0.7, 0.9), Color.from_hsv(i * 0.23 + 0.5, 0.6, 0.7)))
	if query.has("fill"):
		_build_fill(int(query["fill"]))
	elif query.has("mix"):
		_build_mix()
	elif query.has("cases"):
		split = query.has("split")
		_build_cases()
	elif query.has("mats"):
		_build_mats(int(query["mats"]), query.has("big"))
	elif query.has("text"):
		_build_text()
	elif query.has("panels"):
		_build_panels(300, false)
	elif query.has("ui"):
		_build_panels(150, true)
	else:
		_build_sprites(int(query.get("n", "100")), int(query.get("group", "1")), query.has("mip"))


func _make_texture(a: Color, b: Color) -> ImageTexture:
	var image := Image.create(16, 16, false, Image.FORMAT_RGBA8)
	for y in 16:
		for x in 16:
			image.set_pixel(x, y, a if (x / 4 + y / 4) % 2 == 0 else b)
	return ImageTexture.create_from_image(image)


func _build_sprites(n: int, group: int, mip: bool) -> void:
	for i in n:
		var sprite := Sprite2D.new()
		sprite.texture = textures[(i / group) % 4]
		if mip:
			sprite.texture_filter = CanvasItem.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS
		sprite.position = Vector2(10 + (i % 40) * 15, 10 + (i / 40 % 27) * 13)
		add_child(sprite)


func _build_fill(n: int) -> void:
	for i in 4:
		textures.push_back(_make_texture(Color.from_hsv(0.1 + i * 0.23, 0.5, 0.8, 0.5), Color.from_hsv(i * 0.19, 0.9, 0.6, 0.5)))
	for i in n:
		var sprite := Sprite2D.new()
		sprite.texture = textures[i % 8]
		sprite.scale = Vector2(10, 10)
		sprite.position = Vector2(80 + (i % 7) * 80, 80 + (i / 7 % 3) * 100)
		add_child(sprite)


func _build_mats(n: int, big: bool) -> void:
	var materials: Array[ShaderMaterial] = []
	for m in 4:
		var shader := Shader.new()
		var extra := "uniform sampler2D extra : filter_nearest;\n" if m % 2 == 1 else ""
		var tint := "texture(extra, UV).rgb" if m % 2 == 1 else "vec3(0.%d)" % (9 - m)
		shader.code = "shader_type canvas_item;\n" + extra + "void fragment() {\n\tvec4 base = texture(TEXTURE, UV);\n\tCOLOR = vec4(base.rgb * 0.4 + " + tint + " * 0.2 + texture(NORMAL_TEXTURE, UV).rgb * 0.2 + texture(SPECULAR_SHININESS_TEXTURE, UV).rgb * 0.2, 1.0);\n}\n"
		var material := ShaderMaterial.new()
		material.shader = shader
		if m % 2 == 1:
			material.set_shader_parameter("extra", textures[m])
		materials.push_back(material)
	if big:
		# 25 textures: units 1 to 25, past the specular map's unit where a device has 32.
		var shader := Shader.new()
		var code := "shader_type canvas_item;\n"
		var sum := "vec3(0.0)"
		for t in 25:
			code += "uniform sampler2D t%d : filter_nearest;\n" % t
			sum += " + texture(t%d, UV).rgb" % t
		shader.code = code + "void fragment() {\n\tCOLOR = vec4((" + sum + ") / 25.0, 1.0);\n}\n"
		var material := ShaderMaterial.new()
		material.shader = shader
		for t in 25:
			material.set_shader_parameter("t%d" % t, textures[t % 4])
		materials.push_back(material)
	var lit := CanvasTexture.new()
	lit.diffuse_texture = textures[0]
	lit.normal_texture = textures[1]
	lit.specular_texture = textures[2]
	keep.push_back(lit)
	for i in n:
		var sprite := Sprite2D.new()
		# A texture with maps of its own now and then.
		sprite.texture = lit if i % 7 == 5 else textures[i % 4]
		sprite.material = materials[4] if big and i % 8 == 3 else materials[i % 4]
		sprite.position = Vector2(10 + (i % 40) * 15, 10 + (i / 40 % 27) * 13)
		add_child(sprite)


func _build_text() -> void:
	for i in 60:
		var label := Label.new()
		label.text = "Line %d: the quick brown fox" % i
		label.position = Vector2(4 + (i % 3) * 212, 4 + (i / 3) * 17)
		label.add_theme_font_size_override("font_size", 12)
		add_child(label)


func _build_panels(n: int, labels: bool) -> void:
	var style := StyleBoxFlat.new()
	style.bg_color = Color(0.2, 0.3, 0.45)
	style.set_corner_radius_all(6)
	style.set_border_width_all(2)
	style.border_color = Color(0.7, 0.75, 0.8)
	for i in n:
		var panel := Panel.new()
		panel.position = Vector2(4 + (i % 15) * 42, 4 + (i / 15) * 17)
		panel.size = Vector2(38, 15)
		panel.add_theme_stylebox_override("panel", style)
		add_child(panel)
		if labels:
			var label := Label.new()
			label.text = str(i)
			label.add_theme_font_size_override("font_size", 10)
			panel.add_child(label)


var rects := 0

# The texture of the next rect of the cases: the same pixels either way.
func _next(copies: Array) -> Texture2D:
	rects += 1
	return copies[rects % 2 if split else 0]


func _twice(make: Callable) -> Array:
	var copies := [make.call(), make.call()]
	keep.append_array(copies)
	return copies


func _cell(i: int) -> Node2D:
	var item := Node2D.new()
	item.position = Vector2(80 + (i % 4) * 160, 60 + (i / 4) * 120)
	add_child(item)
	return item


func _build_cases() -> void:
	var image := _twice(func(): return _make_texture(Color(0.9, 0.6, 0.2), Color(0.2, 0.4, 0.9, 0.6)))
	var normal := _make_texture(Color(0.8, 0.5, 0.8), Color(0.2, 0.5, 0.8))
	var lit := _twice(func():
		var t := CanvasTexture.new()
		t.diffuse_texture = image[0]
		t.normal_texture = normal
		t.specular_color = Color(1.0, 0.8, 0.6)
		t.specular_shininess = 0.3
		return t)

	# More rects than one instance buffer holds (16,384), so that batches start in a second one.
	var back := Node2D.new()
	add_child(back)
	for i in 17000:
		var at := Vector2((i % 200) * 3.2, (i / 200) * 4.2)
		var color := Color.from_hsv(fmod(i * 0.0137, 1.0), 0.4, 0.35)
		# Untextured in the unsplit picture only in the sense that the texture is white.
		RenderingServer.canvas_item_add_texture_rect(back.get_canvas_item(), Rect2(at, Vector2(2, 3)), _white(i).get_rid(), false, color)

	# Textured rects: plain, region, flipped, transposed, tiled, modulated.
	var item := _cell(0)
	var ci := item.get_canvas_item()
	for i in 4:
		RenderingServer.canvas_item_add_texture_rect(ci, Rect2(-70 + i * 36, -50, 32, 32), _next(image).get_rid(), false, Color(1, 1, 1, 1.0 - i * 0.2))
		RenderingServer.canvas_item_add_texture_rect_region(ci, Rect2(-70 + i * 36, -14, -32 if i % 2 else 32, 32), _next(image).get_rid(), Rect2(i, i, 9, 9), Color.WHITE, i >= 2)
		RenderingServer.canvas_item_add_texture_rect(ci, Rect2(-70 + i * 36, 22, 32, 32), _next(image).get_rid(), true)

	# Nine-patches.
	item = _cell(1)
	item.rotation = 0.2
	ci = item.get_canvas_item()
	for i in 4:
		RenderingServer.canvas_item_add_nine_patch(ci, Rect2(-70 + (i % 2) * 70, -50 + (i / 2) * 52, 64, 46), Rect2(0, 0, 16, 16), _next(image).get_rid(), Vector2(4, 4), Vector2(4, 4), RenderingServer.NINE_PATCH_STRETCH + (i % 3), RenderingServer.NINE_PATCH_STRETCH, i != 3)

	# Primitives (a vertex array of their own) between rects.
	item = _cell(2)
	ci = item.get_canvas_item()
	for i in 4:
		var x := -70.0 + i * 36
		RenderingServer.canvas_item_add_texture_rect(ci, Rect2(x, -50, 30, 20), _next(image).get_rid())
		RenderingServer.canvas_item_add_primitive(ci, PackedVector2Array([Vector2(x, -20), Vector2(x + 30, -24), Vector2(x + 8, 6)]), PackedColorArray([Color.RED, Color.GREEN, Color.BLUE]), PackedVector2Array([Vector2(0, 0), Vector2(1, 0), Vector2(0, 1)]), _next(image).get_rid())
		RenderingServer.canvas_item_add_line(ci, Vector2(x, 14), Vector2(x + 30, 30), Color.WHITE)
		RenderingServer.canvas_item_add_texture_rect(ci, Rect2(x, 34, 30, 20), _next(image).get_rid())

	# Meshes, a multimesh and polygons (vertex arrays of their own) between rects.
	item = _cell(3)
	ci = item.get_canvas_item()
	var quad := QuadMesh.new()
	quad.size = Vector2(24, 24)
	keep.push_back(quad)
	var multimesh := MultiMesh.new()
	multimesh.mesh = quad
	multimesh.instance_count = 5
	for i in 5:
		multimesh.set_instance_transform_2d(i, Transform2D(i * 0.3, Vector2(-60 + i * 30, 40)))
	keep.push_back(multimesh)
	for i in 3:
		var x := -60.0 + i * 45
		RenderingServer.canvas_item_add_texture_rect(ci, Rect2(x, -50, 30, 20), _next(image).get_rid())
		RenderingServer.canvas_item_add_mesh(ci, quad.get_rid(), Transform2D(0.0, Vector2(x + 12, -10)), Color(1, 1, 0, 0.7), image[0].get_rid())
		RenderingServer.canvas_item_add_texture_rect(ci, Rect2(x, 5, 30, 14), _next(image).get_rid())
		RenderingServer.canvas_item_add_circle(ci, Vector2(x + 36, -30), 9.0, Color(0.3, 0.9, 0.5, 0.8))
	RenderingServer.canvas_item_add_multimesh(ci, multimesh.get_rid(), image[0].get_rid())
	RenderingServer.canvas_item_add_texture_rect(ci, Rect2(-20, 20, 40, 14), _next(image).get_rid())

	# A custom material, two items with an instance uniform that differs.
	var shader := Shader.new()
	shader.code = "shader_type canvas_item;\ninstance uniform vec3 tint = vec3(1.0);\nvoid vertex() {\n\tVERTEX.x += sin(VERTEX.y * 0.2) * 4.0;\n}\nvoid fragment() {\n\tCOLOR.rgb = mix(COLOR.rgb, vec3(fract(UV * 3.0), 0.5), 0.5) * tint;\n}\n"
	var material := ShaderMaterial.new()
	material.shader = shader
	for i in 2:
		item = _cell(4)
		item.position.x += i * 70 - 35
		item.material = material
		item.set_instance_shader_parameter("tint", Vector3(1.0, 0.4, 0.4) if i == 0 else Vector3(0.4, 0.6, 1.0))
		for j in 3:
			RenderingServer.canvas_item_add_texture_rect(item.get_canvas_item(), Rect2(-28, -50 + j * 36, 56, 32), _next(image).get_rid())

	# Lit, with a normal map and specular.
	item = _cell(5)
	for i in 4:
		RenderingServer.canvas_item_add_texture_rect(item.get_canvas_item(), Rect2(-70 + (i % 2) * 72, -52 + (i / 2) * 54, 68, 50), _next(lit).get_rid())
	for i in 2:
		var light := PointLight2D.new()
		var gradient := GradientTexture2D.new()
		gradient.fill = GradientTexture2D.FILL_RADIAL
		gradient.fill_from = Vector2(0.5, 0.5)
		gradient.fill_to = Vector2(1.0, 0.5)
		gradient.gradient = Gradient.new()
		gradient.gradient.colors = PackedColorArray([Color.WHITE, Color.BLACK])
		light.texture = gradient
		light.color = Color(1.0, 0.5, 0.2) if i == 0 else Color(0.2, 0.5, 1.0)
		light.height = 30.0
		light.position = item.position + Vector2(-40 + i * 80, -30)
		add_child(light)

	# Clipped, added blending.
	item = _cell(6)
	item.material = CanvasItemMaterial.new()
	item.material.blend_mode = CanvasItemMaterial.BLEND_MODE_ADD
	ci = item.get_canvas_item()
	RenderingServer.canvas_item_set_custom_rect(ci, true, Rect2(-40, -30, 80, 60))
	RenderingServer.canvas_item_set_clip(ci, true)
	for i in 3:
		RenderingServer.canvas_item_add_texture_rect(ci, Rect2(-60 + i * 30, -40 + i * 20, 50, 40), _next(image).get_rid())

	# Text.
	var label := Label.new()
	label.text = "Rect batches 0123"
	label.position = Vector2(490, 150)
	add_child(label)


var _whites: Array = []

func _white(i: int) -> Texture2D:
	if _whites.is_empty():
		_whites = _twice(func(): return _make_texture(Color.WHITE, Color.WHITE))
	# A new batch every 50 rects when split.
	return _whites[(i / 50) % 2 if split else 0]


func _process(_delta: float) -> void:
	frames += 1
	if move:
		position.x = float(frames % 2)
	if measure and frames > 120:
		var rid := get_viewport().get_viewport_rid()
		if frames == 121:
			frame_usec = Time.get_ticks_usec()
		else:
			cpu_ms.push_back(RenderingServer.viewport_get_measured_render_time_cpu(rid))
			gpu_ms.push_back(RenderingServer.viewport_get_measured_render_time_gpu(rid))
		if frames == 721:
			var frame := (Time.get_ticks_usec() - frame_usec) / 600.0 / 1000.0
			JavaScriptBridge.eval("window.BENCH_RESULT = JSON.stringify({method: 'gl_compatibility', cpu_ms: %f, gpu_ms: %f, frame_ms: %f}); window.BENCH_DONE = true" % [_mean(cpu_ms), _mean(gpu_ms), frame], true)
	if frames == 30:
		print("[GLRECTS] ready")
		if shot != "":
			await RenderingServer.frame_post_draw
			get_viewport().get_texture().get_image().save_png(shot)
			get_tree().quit()


# The mean of the middle 80%, so that a stall does not move it.
func _mean(values: Array[float]) -> float:
	values.sort()
	var middle := values.slice(values.size() / 10, values.size() * 9 / 10)
	return middle.reduce(func(sum, v): return sum + v, 0.0) / maxi(middle.size(), 1)


# Rects that alternate textures, sharing batches (task 916): eleven textures of different sizes (more than a batch holds),
# regions, flips, transposes, tiling, ninepatches, untextured rects, a CanvasTexture without maps and one with, mipmap and
# nearest filters, glyphs, MSDF glyphs, a material, a light and a clip. Compared with a build whose batches end at every
# change of texture (`max_batch_textures=1`): the pictures must be identical.
func _build_mix() -> void:
	var list: Array[Texture2D] = []
	for i in 9:
		var image := Image.create(12 + i * 3, 16 + (i % 3) * 5, false, Image.FORMAT_RGBA8)
		for y in image.get_height():
			for x in image.get_width():
				image.set_pixel(x, y, Color.from_hsv(fmod(i * 0.11 + ((x / 3 + y / 3) % 2) * 0.4, 1.0), 0.7, 0.9, 1.0 if (x + y) % 7 else 0.4))
		image.generate_mipmaps()
		list.push_back(ImageTexture.create_from_image(image))
	var plain := CanvasTexture.new()
	plain.diffuse_texture = list[2]
	var mapped := CanvasTexture.new()
	mapped.diffuse_texture = list[3]
	mapped.normal_texture = list[4]
	list.push_back(plain)
	list.push_back(mapped)
	keep.append_array(list)

	var light := PointLight2D.new()
	light.texture = textures[0]
	light.texture_scale = 12.0
	light.position = Vector2(320, 120)
	light.height = 30.0
	add_child(light)

	var font := FontVariation.new()
	font.base_font = ThemeDB.fallback_font
	var msdf := SystemFont.new()
	msdf.multichannel_signed_distance_field = true
	keep.append_array([font, msdf])

	var tinted := ShaderMaterial.new()
	var shader := Shader.new()
	shader.code = "shader_type canvas_item;\nvoid fragment() {\n\tCOLOR = texture(TEXTURE, UV).brga;\n}\n"
	tinted.shader = shader

	for row in 8:
		var item := Node2D.new()
		item.position = Vector2(6, 6 + row * 43)
		add_child(item)
		if row == 2:
			item.texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST
		elif row == 3:
			item.texture_filter = CanvasItem.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS
		elif row == 4:
			item.material = tinted
		var clip := row == 5
		if clip:
			var box := Control.new()
			box.clip_contents = true
			box.size = Vector2(300, 30)
			box.position = item.position
			add_child(box)
			remove_child(item)
			box.add_child(item)
			item.position = Vector2.ZERO
		item.draw.connect(_draw_mix_row.bind(item, row, list, font, msdf))


func _draw_mix_row(item: Node2D, row: int, list: Array[Texture2D], font: Font, msdf: Font) -> void:
	var ci := item.get_canvas_item()
	for i in 24:
		var texture: Texture2D = list[(i * (row + 1)) % list.size()] if row != 1 else list[i % 3]
		var at := Rect2(i * 26.3, (i % 3) * 2.5, 23.7, 27.1)
		var color := Color(1.0 - (i % 5) * 0.1, 0.9, 1.0 - (i % 3) * 0.2, 0.85)
		match i % 8:
			0:
				texture.draw_rect(ci, at, false, color)
			1:
				texture.draw_rect_region(ci, at, Rect2(2.5, 3, 7, 9), color)
			2:
				texture.draw_rect_region(ci, Rect2(at.position, -at.size), Rect2(0, 0, 9, 9), color)
			3:
				texture.draw_rect(ci, at, false, color, true)
			4:
				texture.draw_rect(ci, at, true, color)
			5:
				item.draw_rect(at, color)
			6:
				RenderingServer.canvas_item_add_nine_patch(ci, at, Rect2(Vector2.ZERO, texture.get_size()), texture.get_rid(), Vector2(4, 4), Vector2(4, 4))
			7:
				item.draw_string(font if i % 16 == 7 else msdf, at.position + Vector2(0, 20), "Ag", HORIZONTAL_ALIGNMENT_LEFT, -1, 16, color)
