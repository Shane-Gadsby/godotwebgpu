# Text, textured commands of one canvas texture in a row, items sharing a material and many small lights.
# `-- split` alternates between two copies of each texture, so no command shares its predecessor's texture state: the picture
# must not change. `shot=<path>` saves the picture and quits.
extends Node2D

var frames := 0
var split := false
var shot := ""
var used := 0
var keep: Array[Resource] = []


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a == "split":
			split = true
		elif a.begins_with("shot="):
			shot = a.trim_prefix("shot=")
	_build_text()
	_build_maps()
	_build_materials()
	_build_lights()


func _image(a: Color, b: Color) -> ImageTexture:
	var image := Image.create(16, 16, false, Image.FORMAT_RGBA8)
	for y in 16:
		for x in 16:
			image.set_pixel(x, y, a if (x / 4 + y / 4) % 2 == 0 else b)
	var texture := ImageTexture.create_from_image(image)
	keep.push_back(texture)
	return texture


# Two canvas textures with the same content.
func _twice(diffuse: Texture2D, normal: Texture2D, emission: Texture2D, shininess: float) -> Array:
	var copies := []
	for i in 2:
		var t := CanvasTexture.new()
		t.diffuse_texture = diffuse
		t.normal_texture = normal
		t.emission_texture = emission
		t.emission_energy = 0.7
		t.specular_color = Color(1.0, 0.8, 0.6, shininess)
		t.specular_shininess = 0.3
		copies.push_back(t)
		keep.push_back(t)
	return copies


func _next(copies: Array) -> RID:
	used += 1
	return copies[used % 2 if split else 0].get_rid()


func _build_text() -> void:
	for i in 8:
		var label := Label.new()
		label.text = "Line %d: the quick brown fox jumps over the lazy dog" % i
		label.position = Vector2(4, 2 + i * 14)
		label.add_theme_font_size_override("font_size", 11)
		label.light_mask = 2 # no light reaches the text
		add_child(label)


func _build_maps() -> void:
	var diffuse := _image(Color(0.9, 0.6, 0.2), Color(0.2, 0.4, 0.9, 0.6))
	var normal := _image(Color(0.8, 0.5, 0.8), Color(0.2, 0.5, 0.8))
	var glow := _image(Color(0.0, 0.5, 0.2), Color(0.0, 0.0, 0.0))
	var sets := [_twice(diffuse, normal, null, 1.0), _twice(diffuse, null, glow, 0.5), _twice(diffuse, null, null, 1.0)]
	for s in sets.size():
		var item := Node2D.new()
		item.position = Vector2(0, 122 + s * 50)
		add_child(item)
		var ci := item.get_canvas_item()
		var copies: Array = sets[s]
		# Runs of one texture: rects, then nine-patches, a polygon, primitives and rects again.
		for i in 6:
			RenderingServer.canvas_item_add_texture_rect(ci, Rect2(8 + i * 34, 0, 30, 40), _next(copies))
		for i in 3:
			RenderingServer.canvas_item_add_nine_patch(ci, Rect2(214 + i * 44, 0, 40, 40), Rect2(0, 0, 16, 16), _next(copies), Vector2(4, 4), Vector2(4, 4))
		var points := PackedVector2Array([Vector2(350, 0), Vector2(390, 4), Vector2(384, 40), Vector2(346, 30)])
		var uvs := PackedVector2Array([Vector2(0, 0), Vector2(1, 0), Vector2(1, 1), Vector2(0, 1)])
		RenderingServer.canvas_item_add_polygon(ci, points, PackedColorArray([Color.WHITE]), uvs, _next(copies))
		for i in 2:
			var x := 396.0 + i * 40
			RenderingServer.canvas_item_add_primitive(ci, PackedVector2Array([Vector2(x, 0), Vector2(x + 36, 8), Vector2(x + 10, 40)]), PackedColorArray([Color.WHITE, Color.WHITE, Color.WHITE]), PackedVector2Array([Vector2(0, 0), Vector2(1, 0), Vector2(0, 1)]), _next(copies))
		for i in 4:
			RenderingServer.canvas_item_add_texture_rect(ci, Rect2(480 + i * 34, 0, 30, 40), _next(copies))
		RenderingServer.canvas_item_add_rect(ci, Rect2(618, 0, 16, 40), Color(0.4, 0.8, 0.4))


func _build_materials() -> void:
	var shader := Shader.new()
	shader.code = "shader_type canvas_item;\nuniform sampler2D mask;\nuniform vec4 tint : source_color;\nvoid fragment() {\n\tCOLOR = texture(mask, UV) * tint;\n}\n"
	var materials := []
	for i in 2:
		var material := ShaderMaterial.new()
		material.shader = shader
		material.set_shader_parameter("mask", _image(Color(1, 1, 1), Color(0.3, 0.3, 0.3)))
		material.set_shader_parameter("tint", Color(1.0, 0.4, 0.4) if i == 0 else Color(0.4, 0.6, 1.0))
		materials.push_back(material)
		keep.push_back(material)
	var textures := [_image(Color.WHITE, Color.GRAY), _image(Color.GRAY, Color.WHITE)]
	# 12 items in runs of 6 per material, the texture changing with each: a batch each.
	for i in 12:
		var sprite := Sprite2D.new()
		sprite.texture = textures[i % 2]
		sprite.material = materials[i / 6]
		sprite.centered = false
		sprite.scale = Vector2(2, 2)
		sprite.position = Vector2(8 + i * 36, 282)
		add_child(sprite)


func _build_lights() -> void:
	var gradient := GradientTexture2D.new()
	gradient.fill = GradientTexture2D.FILL_RADIAL
	gradient.fill_from = Vector2(0.5, 0.5)
	gradient.fill_to = Vector2(1.0, 0.5)
	gradient.gradient = Gradient.new()
	gradient.gradient.colors = PackedColorArray([Color.WHITE, Color.BLACK])
	gradient.width = 64
	gradient.height = 64
	keep.push_back(gradient)
	for i in 40:
		var light := PointLight2D.new()
		light.texture = gradient
		light.color = Color.from_hsv(i * 0.17, 0.5, 1.0)
		light.position = Vector2(20 + (i % 10) * 66, 130 + (i / 10) * 60)
		add_child(light)
	# Small sprites, each near a few of the lights.
	var dot := _image(Color.WHITE, Color.WHITE)
	for i in 60:
		var sprite := Sprite2D.new()
		sprite.texture = dot
		sprite.position = Vector2(12 + (i % 20) * 32, 326 + (i / 20) * 12)
		add_child(sprite)


func _process(_delta: float) -> void:
	frames += 1
	if frames == 30 and shot:
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png(shot)
		get_tree().quit()
