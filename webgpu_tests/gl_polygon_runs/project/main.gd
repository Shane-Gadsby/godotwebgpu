# Scenes, picked by the page's query (or `-- key=value` on the command line):
#   n=<N> mode=<same|vcol|mixed|lines|polygon2d>   N nodes, for counting GL calls: a polygon command with one texture and
#                                        one colour, with a colour a vertex, with two textures turn about, Line2D or Polygon2D.
#   cases [split]                        runs of polygons in the states that matter. With `split` an empty rect follows every
#                                        polygon, so that each is drawn on its own: the two pictures must be identical.
#   shot=<path>                          (native) save the picture and quit.
#   sides=<N>                            vertices of each of the `n` polygons (default 6).
#   move                                 the nodes move every frame, so no draw list is kept from an earlier one.
#   draws                                (native) print the canvas draw calls of a frame and quit.
extends Node2D

var split := false
var textures: Array[ImageTexture] = []
var canvas_texture: CanvasTexture
var frames := 0
var shot := ""
var move := false
var draws := false
var sides := 6


func _ready() -> void:
	var query := {}
	var args := OS.get_cmdline_user_args()
	if OS.has_feature("web"):
		args = PackedStringArray(str(JavaScriptBridge.eval("location.search.slice(1)")).split("&", false))
	for a in args:
		var kv := a.split("=")
		query[kv[0]] = kv[1] if kv.size() > 1 else "1"
	shot = query.get("shot", "")
	move = query.has("move")
	draws = query.has("draws")
	sides = int(query.get("sides", "6"))

	textures = [_make_texture(Color(0.9, 0.6, 0.2), Color(0.2, 0.4, 0.9)), _make_texture(Color(0.3, 0.9, 0.3), Color(0.8, 0.2, 0.7))]
	if query.has("cases"):
		split = query.has("split")
		_build_cases()
	else:
		_build_count(int(query.get("n", "1")), query.get("mode", "same"))


func _make_texture(a: Color, b: Color) -> ImageTexture:
	var image := Image.create(16, 16, false, Image.FORMAT_RGBA8)
	for y in 16:
		for x in 16:
			image.set_pixel(x, y, a if (x / 4 + y / 4) % 2 == 0 else b)
	return ImageTexture.create_from_image(image)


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


# 8 bits a channel.
func _rainbow(count: int, seed := 0) -> PackedColorArray:
	var colors := PackedColorArray()
	for i in count:
		colors.push_back(Color8((seed * 31 + i * 97) % 256, (i * 57 + 80) % 256, 255 - (i * 41) % 256, 255 - (i % 12) * 10))
	return colors


func _build_count(n: int, mode: String) -> void:
	for i in n:
		var at := Vector2(4 + (i % 50) * 12, 4 + (i / 50) * 12)
		if mode == "lines":
			var line := Line2D.new()
			line.position = at
			line.width = 3.0
			line.points = PackedVector2Array([Vector2(-4, -4), Vector2(0, 2), Vector2(3, -3), Vector2(5, 4), Vector2(8, 0)])
			line.joint_mode = Line2D.LINE_JOINT_ROUND
			add_child(line)
			continue
		var shape := _shape(Vector2.ZERO, 5.0, sides)
		if mode == "polygon2d":
			# Polygon2D draws a mesh, not a polygon command, so it is not part of any run.
			var polygon := Polygon2D.new()
			polygon.position = at
			polygon.polygon = shape
			polygon.uv = shape
			polygon.color = Color(0.8, 0.7, 0.4)
			polygon.texture = textures[0]
			add_child(polygon)
			continue
		var colors := _rainbow(sides, i) if mode == "vcol" else PackedColorArray([Color(0.8, 0.7, 0.4)])
		_polygon(_item(at), shape, colors, _uvs(shape), textures[i % 2 if mode == "mixed" else 0])


func _item(at: Vector2, material: Material = null) -> Node2D:
	var item := Node2D.new()
	item.position = at
	item.material = material
	add_child(item)
	return item


# One polygon command, a fan over the points.
func _polygon(item: CanvasItem, points: PackedVector2Array, colors: PackedColorArray, uvs := PackedVector2Array(), tex: Texture2D = null, indexed := true) -> void:
	var indices := PackedInt32Array()
	var p := points
	var c := colors
	var u := uvs
	for i in range(1, points.size() - 1):
		indices.append_array([0, i, i + 1])
	if not indexed:
		p = PackedVector2Array()
		c = PackedColorArray()
		u = PackedVector2Array()
		for i in indices:
			p.push_back(points[i])
			c.push_back(colors[i if colors.size() > 1 else 0])
			if not uvs.is_empty():
				u.push_back(uvs[i])
		indices = PackedInt32Array()
	RenderingServer.canvas_item_add_triangle_array(item.get_canvas_item(), indices, p, c, u, PackedInt32Array(), PackedFloat32Array(), tex.get_rid() if tex else RID())
	_split(item)


func _split(item: CanvasItem) -> void:
	if split:
		RenderingServer.canvas_item_add_rect(item.get_canvas_item(), Rect2(), Color.WHITE)


func _material(code: String) -> ShaderMaterial:
	var shader := Shader.new()
	shader.code = "shader_type canvas_item;\n" + code
	var material := ShaderMaterial.new()
	material.shader = shader
	return material


func _build_cases() -> void:
	var one := PackedColorArray([Color(0.3, 0.9, 0.5, 0.8)])
	var white := PackedColorArray([Color.WHITE])
	var points := _shape(Vector2.ZERO, 16.0, 8)
	var uvs := _uvs(points)

	# 80 items, each with its own transform and modulation, one texture, overlapping (more than one run).
	for i in 80:
		var item := _item(Vector2(24 + (i % 20) * 30, 24 + (i / 20) * 26))
		item.rotation = i * 0.13
		item.scale = Vector2(1.0 + (i % 3) * 0.2, 1.0)
		item.modulate = Color(1.0, 1.0 - (i % 5) * 0.1, 1.0, 0.9)
		item.self_modulate = Color(1.0, 1.0, 1.0 - (i % 7) * 0.08)
		var colors: PackedColorArray = [white, one, _rainbow(8, i)][i % 3]
		_polygon(item, points, colors, uvs, textures[0], i % 11 != 5)

	# Many polygons in one item, untextured, and wide polylines (triangle strips).
	var item := _item(Vector2(0, 140))
	for i in 12:
		_polygon(item, _shape(Vector2(20 + i * 22, 0), 16.0, 5 + i % 4), one if i % 2 else _rainbow(5 + i % 4, i))
	for i in 6:
		var x := 300.0 + i * 50
		RenderingServer.canvas_item_add_polyline(item.get_canvas_item(), PackedVector2Array([Vector2(x, -14), Vector2(x + 20, 10), Vector2(x + 34, -12), Vector2(x + 46, 14)]), _rainbow(4, i), 5.0)
		_split(item)

	# A large polygon, over the size that is copied, between small ones.
	item = _item(Vector2(60, 190))
	_polygon(item, _shape(Vector2.ZERO, 20.0, 6), one)
	_polygon(item, _shape(Vector2(20, 0), 28.0, 400), white, _uvs(_shape(Vector2(20, 0), 28.0, 400)), textures[0])
	_polygon(item, _shape(Vector2(40, 0), 20.0, 6), one)

	# A material that reads COLOR, UV, VERTEX and the world matrix, with an instance uniform that differs between items.
	var material := _material("instance uniform vec3 tint = vec3(1.0);\nvarying float x;\nvoid vertex() {\n\tVERTEX += vec2(sin(VERTEX.y * 0.3) * 3.0, 0.0);\n\tx = fract((MODEL_MATRIX * vec4(VERTEX, 0.0, 1.0)).x / 24.0);\n}\nvoid fragment() {\n\tCOLOR.rgb = mix(COLOR.rgb, vec3(fract(UV * 3.0), x), 0.5) * tint;\n}\n")
	for i in 40:
		item = _item(Vector2(140 + (i % 20) * 24, 180 + (i / 20) * 24), material)
		item.set_instance_shader_parameter("tint", Vector3(1.0, 0.4 + (i % 4) * 0.2, 0.4 + (i % 3) * 0.3))
		_polygon(item, points, _rainbow(8, i), uvs, textures[0])

	# VERTEX_ID: these must keep their own numbering.
	var ids := _material("varying float id;\nvoid vertex() {\n\tid = float(VERTEX_ID) / 8.0;\n}\nvoid fragment() {\n\tCOLOR = vec4(id, 1.0 - id, 0.5, 1.0);\n}\n")
	for i in 6:
		_polygon(_item(Vector2(30 + i * 36, 250), ids), points, white)

	# Two lights, a normal map and specular.
	canvas_texture = CanvasTexture.new()
	canvas_texture.diffuse_texture = textures[0]
	canvas_texture.normal_texture = _make_texture(Color(0.8, 0.5, 0.8), Color(0.2, 0.5, 0.8))
	canvas_texture.specular_color = Color(1.0, 0.8, 0.6)
	canvas_texture.specular_shininess = 0.3
	for i in 10:
		item = _item(Vector2(280 + i * 34, 255))
		item.rotation = i * 0.4
		_polygon(item, points, white, uvs, canvas_texture)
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
		light.position = Vector2(340 + i * 200, 235)
		add_child(light)

	# Clipped to a rectangle, added blending.
	var add := CanvasItemMaterial.new()
	add.blend_mode = CanvasItemMaterial.BLEND_MODE_ADD
	item = _item(Vector2(80, 320), add)
	RenderingServer.canvas_item_set_custom_rect(item.get_canvas_item(), true, Rect2(-30, -20, 80, 40))
	RenderingServer.canvas_item_set_clip(item.get_canvas_item(), true)
	for i in 4:
		_polygon(item, _shape(Vector2(i * 14 - 20, 0), 30.0, 6), _rainbow(6, i))

	# Other commands between polygons.
	item = _item(Vector2(240, 320))
	var ci := item.get_canvas_item()
	_polygon(item, _shape(Vector2(-40, 0), 24.0, 6), one)
	_polygon(item, _shape(Vector2(-20, 0), 24.0, 6), _rainbow(6))
	RenderingServer.canvas_item_add_rect(ci, Rect2(-30, -30, 30, 30), Color(1, 0, 0, 0.6))
	_polygon(item, _shape(Vector2(10, 0), 24.0, 6), one)
	_polygon(item, _shape(Vector2(30, 0), 24.0, 6), white, uvs.slice(0, 6), textures[0])
	_polygon(item, _shape(Vector2(50, 0), 24.0, 6), white, uvs.slice(0, 6), textures[1])
	RenderingServer.canvas_item_add_texture_rect(ci, Rect2(60, -8, 16, 16), textures[0].get_rid())
	_polygon(item, _shape(Vector2(90, 0), 16.0, 6), white)


func _process(_delta: float) -> void:
	frames += 1
	if move:
		position.x = frames % 2
	if draws and frames == 30:
		print("[GLPOLYGONRUNS] draws=%d" % RenderingServer.viewport_get_render_info(get_viewport().get_viewport_rid(), RenderingServer.VIEWPORT_RENDER_INFO_TYPE_CANVAS, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME))
		get_tree().quit()
	elif frames == 30:
		if shot != "":
			get_viewport().get_texture().get_image().save_png(shot)
			get_tree().quit()
		print("[GLPOLYGONRUNS] ready")
