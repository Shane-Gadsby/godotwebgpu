# Scenes picked by the page's query (or `-- key=value` on the command line):
#   poly=<N>              N static Polygon2D nodes, for counting GL calls.
#   rects=<N> [every=<K>] N sprites of one texture whose modulate changes every K (default 4), for counting draws.
#   cases [ref]           Polygon2D and MeshInstance2D nodes in the states that matter, and rects with differing modulate.
#                         With `ref` each MeshInstance2D is a MultiMeshInstance2D of one instance (the renderer's
#                         per-attribute path) and each rect has its own copy of the texture (a batch of its own): the two
#                         pictures must be identical.
# `shot=<path>` saves the picture and quits (native).
extends Node2D

var frames := 0
var ref := false
var texture: ImageTexture
var other_texture: ImageTexture
var shot := ""


func _ready() -> void:
	var query := {}
	var args := OS.get_cmdline_user_args()
	if OS.has_feature("web"):
		args = PackedStringArray(str(JavaScriptBridge.eval("location.search.slice(1)")).split("&", false))
	for a in args:
		var kv := a.split("=")
		query[kv[0]] = kv[1] if kv.size() > 1 else "1"
	shot = query.get("shot", "")

	texture = _make_texture(Color(0.9, 0.6, 0.2), Color(0.2, 0.4, 0.9))
	other_texture = _make_texture(Color(0.9, 0.6, 0.2), Color(0.2, 0.4, 0.9))
	if query.has("cases"):
		ref = query.has("ref")
		_build_cases()
	elif query.has("poly"):
		var n := int(query["poly"])
		for i in n:
			var p := _polygon2d(self, Vector2(10 + (i % 50) * 12, 10 + (i / 50) * 12), 5.0)
			p.color = Color(0.8, 0.7, 0.4)
	else:
		var every := int(query.get("every", "4"))
		for i in int(query.get("rects", "1000")):
			var sprite := Sprite2D.new()
			sprite.texture = texture
			sprite.scale = Vector2(0.5, 0.5)
			sprite.position = Vector2(8 + (i % 50) * 12, 8 + (i / 50) * 12)
			sprite.self_modulate = Color.from_hsv(fmod((i / every) * 0.13, 1.0), 0.5, 1.0)
			add_child(sprite)


func _process(_delta: float) -> void:
	frames += 1
	if frames == 5:
		print("[GLITEMS] ready")
		if shot != "":
			await RenderingServer.frame_post_draw
			get_viewport().get_texture().get_image().save_png(shot)
			get_tree().quit()


func _make_texture(a: Color, b: Color) -> ImageTexture:
	var image := Image.create(16, 16, false, Image.FORMAT_RGBA8)
	for y in 16:
		for x in 16:
			image.set_pixel(x, y, a if (x / 4 + y / 4) % 2 == 0 else b)
	return ImageTexture.create_from_image(image)


func _shape(radius: float, sides: int) -> PackedVector2Array:
	var points := PackedVector2Array()
	for i in sides:
		points.push_back(Vector2.from_angle(TAU * i / sides + 0.2) * radius * (1.0 if i % 2 == 0 else 0.8))
	return points


func _polygon2d(parent: Node, at: Vector2, radius: float) -> Polygon2D:
	var polygon := Polygon2D.new()
	polygon.polygon = _shape(radius, 6)
	polygon.position = at
	parent.add_child(polygon)
	return polygon


func _cell(i: int) -> Vector2:
	return Vector2(50 + (i % 6) * 100, 45 + (i / 6) * 85)


func _array_mesh(colored: bool, surfaces: int) -> ArrayMesh:
	var mesh := ArrayMesh.new()
	for s in surfaces:
		var points := _shape(30.0 - s * 12.0, 7)
		var indices := PackedInt32Array()
		var uvs := PackedVector2Array()
		var colors := PackedColorArray()
		for i in points.size():
			uvs.push_back(points[i] / 48.0 + Vector2(0.5, 0.5))
			colors.push_back(Color.from_hsv(i * 0.14 + s * 0.5, 0.6, 1.0, 0.9))
		for i in range(1, points.size() - 1):
			indices.append_array([0, i, i + 1])
		var arrays := []
		arrays.resize(Mesh.ARRAY_MAX)
		arrays[Mesh.ARRAY_VERTEX] = points
		arrays[Mesh.ARRAY_INDEX] = indices
		arrays[Mesh.ARRAY_TEX_UV] = uvs
		if colored:
			arrays[Mesh.ARRAY_COLOR] = colors
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	return mesh


# A MeshInstance2D, or in the reference picture a MultiMeshInstance2D of one instance of the same mesh.
func _mesh_item(mesh: Mesh, at: Vector2, tex: Texture2D = null) -> CanvasItem:
	var item: Node2D
	if ref:
		var multimesh := MultiMesh.new()
		multimesh.mesh = mesh
		multimesh.instance_count = 1
		multimesh.set_instance_transform_2d(0, Transform2D())
		item = MultiMeshInstance2D.new()
		item.multimesh = multimesh
	else:
		item = MeshInstance2D.new()
		item.mesh = mesh
	item.texture = tex
	item.position = at
	add_child(item)
	return item


func _material(code: String) -> ShaderMaterial:
	var shader := Shader.new()
	shader.code = "shader_type canvas_item;\n" + code
	var material := ShaderMaterial.new()
	material.shader = shader
	return material


func _build_cases() -> void:
	# Polygon2D: a colour, a colour a vertex, textured, modulated, custom shaders, two surfaces' worth of polygons.
	_polygon2d(self, _cell(0), 30.0).color = Color(0.3, 0.8, 0.4, 0.8)
	var p := _polygon2d(self, _cell(1), 30.0)
	p.vertex_colors = PackedColorArray([Color.RED, Color.GREEN, Color.BLUE, Color.YELLOW, Color.WHITE, Color.CYAN])
	p = _polygon2d(self, _cell(2), 30.0)
	p.texture = texture
	p.modulate = Color(1.0, 0.6, 0.6)
	p.self_modulate = Color(0.9, 1.0, 0.7, 0.8)
	p = _polygon2d(self, _cell(3), 30.0)
	p.material = _material("instance uniform vec4 tint : source_color = vec4(1.0);\nvoid fragment() { COLOR = tint; }")
	p.set_instance_shader_parameter("tint", Color(0.8, 0.2, 0.7))
	_polygon2d(self, _cell(4), 30.0).material = _material("void vertex() { COLOR.rgb = vec3(float(VERTEX_ID) / 6.0, MODEL_MATRIX[3].x / 640.0, VERTEX.y / 60.0 + 0.5); }")
	# A skinned one: its mesh goes through a mesh instance.
	var skeleton := Skeleton2D.new()
	skeleton.position = _cell(5)
	add_child(skeleton)
	var bone := Bone2D.new()
	bone.rest = Transform2D()
	bone.set_autocalculate_length_and_angle(false)
	bone.set_length(16.0)
	skeleton.add_child(bone)
	bone.rotation = 0.5
	p = _polygon2d(skeleton, Vector2(), 30.0)
	p.color = Color(0.9, 0.8, 0.2)
	p.add_bone(skeleton.get_path_to(bone), PackedFloat32Array([1, 1, 1, 0, 0, 0]))
	p.skeleton = p.get_path_to(skeleton)

	# Meshes: without vertex colours, with, textured, two surfaces, lit, clipped.
	_mesh_item(_array_mesh(false, 1), _cell(6)).modulate = Color(0.4, 0.7, 1.0)
	var shared := _array_mesh(true, 2)
	_mesh_item(shared, _cell(7), texture)
	_mesh_item(shared, _cell(8))  # The same vertex arrays again, after whatever the one before left enabled.
	var lit := _mesh_item(_array_mesh(true, 1), _cell(9), texture)
	lit.self_modulate = Color(0.8, 0.9, 1.0)
	var light := PointLight2D.new()
	light.position = _cell(9) + Vector2(20, -10)
	var gradient := GradientTexture2D.new()
	gradient.width = 128
	gradient.height = 128
	gradient.fill = GradientTexture2D.FILL_RADIAL
	gradient.fill_from = Vector2(0.5, 0.5)
	gradient.fill_to = Vector2(1.0, 0.5)
	gradient.gradient = Gradient.new()
	gradient.gradient.colors = PackedColorArray([Color.WHITE, Color(0, 0, 0, 0)])
	light.texture = gradient
	add_child(light)
	var clip := Control.new()
	clip.position = _cell(10) - Vector2(20, 20)
	clip.size = Vector2(40, 40)
	clip.clip_contents = true
	add_child(clip)
	var clipped := Polygon2D.new()
	clipped.polygon = _shape(30.0, 6)
	clipped.position = Vector2(20, 20)
	clip.add_child(clipped)

	# Polygons after the meshes: their draw data is kept apart from the meshes'.
	var polygons := Node2D.new()
	add_child(polygons)
	for i in 2:
		var points := Transform2D(0.0, _cell(11) + Vector2(i * 35, 40)) * _shape(16.0, 5)
		var color := Color.from_hsv(0.3 + i * 0.4, 0.8, 0.9)
		RenderingServer.canvas_item_add_triangle_array(polygons.get_canvas_item(), Geometry2D.triangulate_polygon(points), points, PackedColorArray([color]))

	# Rects whose modulate differs from their neighbours', and LCD rects, whose modulate is also the blend colour.
	for i in 24:
		var sprite := Sprite2D.new()
		sprite.texture = texture if not ref or i % 2 == 0 else other_texture
		sprite.position = _cell(12) + Vector2((i % 12) * 30, (i / 12) * 24)
		sprite.self_modulate = Color.from_hsv(fmod((i / 3) * 0.13, 1.0), 0.6, 1.0, 0.9)
		add_child(sprite)
	for i in 4:
		var item := Node2D.new()
		item.position = _cell(18) + Vector2(i * 40, 0)
		item.modulate = Color.from_hsv(i * 0.21, 0.7, 1.0)
		add_child(item)
		var tex := texture if not ref or i % 2 == 0 else other_texture
		RenderingServer.canvas_item_add_lcd_texture_rect_region(item.get_canvas_item(), Rect2(0, 0, 32, 32), tex.get_rid(), Rect2(0, 0, 16, 16), Color(1.0, 0.9, 0.8))
