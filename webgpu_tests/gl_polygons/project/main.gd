# Two scenes, picked by the page's query (or `-- key=value` on the command line):
#   n=<N> [tex=1]     N static polygons, each a command of its own, for counting GL calls.
#   cases [mesh]      polygons in the states that matter (colours, texture, modulate, material, lights, clipping, other
#                     commands in between). With `mesh` every polygon is drawn as a mesh with the same vertices instead,
#                     whose vertices live in a mesh's buffers instead: the two pictures must be identical.
extends Node2D

var as_mesh := false
var texture: ImageTexture
var meshes: Array[ArrayMesh] = []
var quad_mesh: QuadMesh
var canvas_texture: CanvasTexture
var frames := 0


func _ready() -> void:
	var query := {}
	var args := OS.get_cmdline_user_args()
	if OS.has_feature("web"):
		args = PackedStringArray(str(JavaScriptBridge.eval("location.search.slice(1)")).split("&", false))
	for a in args:
		var kv := a.split("=")
		query[kv[0]] = kv[1] if kv.size() > 1 else "1"

	texture = _make_texture(Color(0.9, 0.6, 0.2), Color(0.2, 0.4, 0.9))
	if query.has("cases"):
		as_mesh = query.has("mesh")
		_build_cases()
	else:
		_build_count(int(query.get("n", "1")), query.has("tex"))


func _make_texture(a: Color, b: Color) -> ImageTexture:
	var image := Image.create(16, 16, false, Image.FORMAT_RGBA8)
	for y in 16:
		for x in 16:
			image.set_pixel(x, y, a if (x / 4 + y / 4) % 2 == 0 else b)
	return ImageTexture.create_from_image(image)


func _build_count(n: int, textured: bool) -> void:
	var item := Node2D.new()
	add_child(item)
	for i in n:
		var at := Vector2(4 + (i % 50) * 12, 4 + (i / 50) * 12)
		var points := _shape(at, 5.0, 6)
		_polygon(item, points, PackedColorArray([Color(0.8, 0.7, 0.4)]), _uvs(points) if textured else PackedVector2Array(), texture if textured else null)


func _shape(center: Vector2, radius: float, sides: int) -> PackedVector2Array:
	var points := PackedVector2Array()
	for i in sides:
		points.push_back(center + Vector2.from_angle(TAU * i / sides + 0.2) * radius * (1.0 if i % 2 == 0 else 0.8))
	return points


func _uvs(points: PackedVector2Array) -> PackedVector2Array:
	var uvs := PackedVector2Array()
	for p in points:
		uvs.push_back(p / 48.0)
	return uvs


# One polygon command (or its mesh twin), a fan over the points.
func _polygon(item: CanvasItem, points: PackedVector2Array, colors: PackedColorArray, uvs := PackedVector2Array(), tex: Texture2D = null) -> void:
	var indices := PackedInt32Array()
	for i in range(1, points.size() - 1):
		indices.append_array([0, i, i + 1])
	if not as_mesh:
		RenderingServer.canvas_item_add_triangle_array(item.get_canvas_item(), indices, points, colors, uvs, PackedInt32Array(), PackedFloat32Array(), tex.get_rid() if tex else RID())
		return
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = points
	arrays[Mesh.ARRAY_INDEX] = indices
	if not uvs.is_empty():
		arrays[Mesh.ARRAY_TEX_UV] = uvs
	if colors.size() > 1:
		arrays[Mesh.ARRAY_COLOR] = colors
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	meshes.push_back(mesh)
	RenderingServer.canvas_item_add_mesh(item.get_canvas_item(), mesh.get_rid(), Transform2D(), colors[0] if colors.size() == 1 else Color.WHITE, tex.get_rid() if tex else RID())


func _cell(i: int) -> Node2D:
	var item := Node2D.new()
	item.position = Vector2(80 + (i % 4) * 160, 60 + (i / 4) * 120)
	add_child(item)
	return item


func _material(code: String) -> ShaderMaterial:
	var shader := Shader.new()
	shader.code = "shader_type canvas_item;\n" + code
	var material := ShaderMaterial.new()
	material.shader = shader
	return material


# 8 bits a channel, so that a mesh's colour array holds the same values as a polygon's.
func _rainbow(count: int) -> PackedColorArray:
	var colors := PackedColorArray()
	for i in count:
		colors.push_back(Color8((i * 97) % 256, (i * 57 + 80) % 256, 255 - (i * 41) % 256, 255 - i * 10))
	return colors


func _build_cases() -> void:
	var one := PackedColorArray([Color(0.3, 0.9, 0.5, 0.8)])
	var white := PackedColorArray([Color.WHITE])
	var points := _shape(Vector2.ZERO, 48.0, 8)
	var uvs := _uvs(points)

	_polygon(_cell(0), points, _rainbow(8))
	_polygon(_cell(1), points, one)

	var item := _cell(2)
	item.rotation = 0.3
	_polygon(item, points, white, uvs, texture)

	item = _cell(3)
	item.modulate = Color(0.9, 0.5, 1.0)
	item.self_modulate = Color(1.0, 1.0, 0.6, 0.9)
	_polygon(item, points, one, uvs, texture)

	# A material that reads COLOR, UV and VERTEX, with an instance uniform that differs between two items.
	var material := _material("instance uniform vec3 tint = vec3(1.0);\nvoid vertex() {\n\tVERTEX += vec2(sin(VERTEX.y * 0.2) * 4.0, 0.0);\n}\nvoid fragment() {\n\tCOLOR.rgb = mix(COLOR.rgb, vec3(fract(UV * 3.0), 0.5), 0.5) * tint;\n}\n")
	for i in 2:
		item = _cell(4)
		item.position.x += i * 40 - 20
		item.scale = Vector2(0.6, 0.8)
		item.material = material
		item.set_instance_shader_parameter("tint", Vector3(1.0, 0.4, 0.4) if i == 0 else Vector3(0.4, 0.6, 1.0))
		_polygon(item, points, _rainbow(8), uvs, texture)

	# Two lights, a normal map and specular.
	canvas_texture = CanvasTexture.new()
	canvas_texture.diffuse_texture = texture
	canvas_texture.normal_texture = _make_texture(Color(0.8, 0.5, 0.8), Color(0.2, 0.5, 0.8))
	canvas_texture.specular_color = Color(1.0, 0.8, 0.6)
	canvas_texture.specular_shininess = 0.3
	item = _cell(5)
	_polygon(item, points, white, uvs, canvas_texture)
	_polygon(item, _shape(Vector2(30, 10), 24.0, 5), one)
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

	# Clipped to a rectangle, added blending.
	item = _cell(6)
	item.material = CanvasItemMaterial.new()
	item.material.blend_mode = CanvasItemMaterial.BLEND_MODE_ADD
	RenderingServer.canvas_item_set_custom_rect(item.get_canvas_item(), true, Rect2(-30, -20, 60, 40))
	RenderingServer.canvas_item_set_clip(item.get_canvas_item(), true)
	_polygon(item, points, _rainbow(8))
	_polygon(item, _shape(Vector2(10, 0), 30.0, 6), one)

	# Other commands between polygons in one item: none of them may see what a polygon left behind.
	item = _cell(7)
	var ci := item.get_canvas_item()
	_polygon(item, _shape(Vector2(-40, -20), 24.0, 6), one)
	RenderingServer.canvas_item_add_rect(ci, Rect2(-30, -30, 30, 30), Color(1, 0, 0, 0.6))
	_polygon(item, _shape(Vector2(0, -20), 24.0, 6), _rainbow(6))
	RenderingServer.canvas_item_add_primitive(ci, PackedVector2Array([Vector2(-10, -20), Vector2(30, -40), Vector2(20, 10)]), PackedColorArray([Color.RED, Color.GREEN, Color.BLUE]), PackedVector2Array(), RID())
	_polygon(item, _shape(Vector2(30, 0), 24.0, 6), white, uvs.slice(0, 6), texture)
	var quad := QuadMesh.new()
	quad.size = Vector2(20, 20)
	quad_mesh = quad
	RenderingServer.canvas_item_add_mesh(ci, quad.get_rid(), Transform2D(0.0, Vector2(20, 20)), Color(1, 1, 0, 0.7))
	_polygon(item, _shape(Vector2(-20, 20), 24.0, 6), one)
	RenderingServer.canvas_item_add_texture_rect(ci, Rect2(0, 20, 16, 16), texture.get_rid())
	_polygon(item, _shape(Vector2(10, 30), 16.0, 6), white)


func _process(_delta: float) -> void:
	frames += 1
	if frames == 30:
		print("[GLPOLYGONS] ready")
