# 2D shadows (PointLight2D, DirectionalLight2D, LightOccluder2D), picked by the page's query (or `-- key=value`):
#   (nothing)          8 shadowed lights and 500 occluders, all still.
#   move=1             the same with one light moving.
#   cases=1 [at=<K>]   every kind of light and occluder, then the first K changes of _change(), one every few frames.
#   cases=1 fresh=<K>  the same K changes made before the first frame, so that nothing was drawn before them: a shadow atlas
#                      that missed a change gives another picture for `at=K` than for `fresh=K`.
# `shots=<dir>` (native) saves <dir>/<K>.png for K = 0 .. CHANGES, one change at a time, and quits; `fresh=<K> shot=<png>`
# saves one.
extends Node2D

const CHANGES := 16
const SETTLE := 4

var query := {}
var lights: Array[PointLight2D] = []
var occluders: Array[LightOccluder2D] = []
var directional: DirectionalLight2D
var sub: SubViewport
var moving: PointLight2D
var time := 0.0


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	if OS.has_feature("web"):
		args = PackedStringArray(str(JavaScriptBridge.eval("location.search.slice(1)")).split("&", false))
	for a in args:
		var kv := a.split("=")
		query[kv[0]] = kv[1] if kv.size() > 1 else "1"

	var floor_rect := ColorRect.new()
	floor_rect.size = Vector2(640, 360)
	floor_rect.color = Color(0.55, 0.55, 0.55)
	add_child(floor_rect)
	var dark := CanvasModulate.new()
	dark.color = Color(0.15, 0.15, 0.15)
	add_child(dark)

	if query.has("cases"):
		_cases()
		for k in int(query.get("fresh", "0")):
			_change(k + 1)
	else:
		_grid()

	await _frames(12)
	if query.has("shots"):
		for k in CHANGES + 1:
			if k > 0:
				_change(k)
				await _frames(SETTLE)
			_save(query["shots"].path_join("%d.png" % k))
	else:
		for k in int(query.get("at", "0")):
			_change(k + 1)
			await _frames(SETTLE)
		await _frames(SETTLE)
	print("[GLSHADOWS] ready")
	if query.has("shot"):
		_save(query["shot"])
	if query.has("shot") or query.has("shots"):
		print("[GLSHADOWS] adapter ", RenderingServer.get_video_adapter_name())
		get_tree().quit()


func _frames(n: int) -> void:
	for f in n:
		await RenderingServer.frame_post_draw


func _save(path: String) -> void:
	get_viewport().get_texture().get_image().save_png(path)


func _process(delta: float) -> void:
	if moving:
		time += delta
		moving.position = Vector2(100, 90) + Vector2.from_angle(time * 2.0) * 30.0


func _light(at: Vector2, color: Color, size := 160, parent: Node = self) -> PointLight2D:
	var gradient := Gradient.new()
	gradient.set_color(0, Color(1, 1, 1, 1))
	gradient.set_color(1, Color(1, 1, 1, 0))
	var texture := GradientTexture2D.new()
	texture.gradient = gradient
	texture.width = size
	texture.height = size
	texture.fill = GradientTexture2D.FILL_RADIAL
	texture.fill_from = Vector2(0.5, 0.5)
	texture.fill_to = Vector2(0.5, 0.0)
	var light := PointLight2D.new()
	light.texture = texture
	light.position = at
	light.color = color
	light.shadow_enabled = true
	parent.add_child(light)
	return light


func _occluder(at: Vector2, points: PackedVector2Array, closed := true, parent: Node = self) -> LightOccluder2D:
	var polygon := OccluderPolygon2D.new()
	polygon.polygon = points
	polygon.closed = closed
	var o := LightOccluder2D.new()
	o.occluder = polygon
	o.position = at
	parent.add_child(o)
	return o


func _box(r: float) -> PackedVector2Array:
	return PackedVector2Array([Vector2(-r, -r), Vector2(r, -r), Vector2(r, r), Vector2(-r, r)])


func _grid() -> void:
	for i in 8:
		lights.append(_light(Vector2(80 + (i % 4) * 160, 90 + (i / 4) * 180), Color.from_hsv(i / 8.0, 0.4, 1.0)))
	for i in 500:
		_occluder(Vector2(14 + (i % 25) * 25.5, 10 + (i / 25) * 17.8), _box(2.5))
	if query.has("move"):
		moving = lights[0]


func _cases() -> void:
	var filters := [Light2D.SHADOW_FILTER_NONE, Light2D.SHADOW_FILTER_PCF5, Light2D.SHADOW_FILTER_PCF13]
	for i in 6:
		var l := _light(Vector2(90 + (i % 3) * 220, 90 + (i / 3) * 180), Color.from_hsv(i / 6.0, 0.4, 1.0), 180)
		l.shadow_filter = filters[i % 3]
		l.shadow_filter_smooth = [0.0, 2.0, 8.0][i % 3] if i >= 3 else 0.0
		lights.append(l)
	lights[1].rotation = 0.6
	lights[1].scale = Vector2(1.4, 0.8)
	# A light whose origin is outside its own texture's rect: an occluder between the two still shades it.
	lights[3].offset = Vector2(130, -20)
	# A ring of small occluders around each light, from close by to past the edge of its texture, on every side and diagonal.
	for l in lights:
		var at := l.position
		for j in 24:
			var reach: float = [30.0, 60.0, 88.0, 96.0, 130.0, 180.0][(j * 5) % 6]
			var p := at + Vector2.from_angle(j * TAU / 24.0 + 0.05) * reach
			var o := _occluder(p, _box(3.0 + (j % 3)) if j % 4 else PackedVector2Array([Vector2(-7, 0), Vector2(0, 5), Vector2(7, -2)]), j % 4 != 0)
			o.occluder.cull_mode = (j % 3) as OccluderPolygon2D.CullMode
			occluders.append(o)
	directional = DirectionalLight2D.new()
	directional.shadow_enabled = true
	directional.energy = 0.25
	directional.rotation = 0.7
	directional.max_distance = 300
	add_child(directional)
	# A second viewport whose lights use the same shadow atlas rows.
	sub = SubViewport.new()
	sub.size = Vector2i(160, 90)
	sub.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(sub)
	var floor_rect := ColorRect.new()
	floor_rect.size = Vector2(160, 90)
	sub.add_child(floor_rect)
	_light(Vector2(60, 45), Color(1, 0.3, 0.3), 128, sub)
	_occluder(Vector2(90, 45), _box(6), true, sub)
	var view := TextureRect.new()
	view.texture = sub.get_texture()
	view.position = Vector2(240, 135)
	add_child(view)


func _change(k: int) -> void:
	match k:
		1:
			occluders[0].position += Vector2(5, 9)
		2:
			occluders[1].occluder.polygon = _box(10)
		3:
			# The same number of points: the polygon's buffers are written again, not made again.
			occluders[2].occluder.polygon = _box(9)
		4:
			occluders[25].occluder.cull_mode = OccluderPolygon2D.CULL_CLOCKWISE
			occluders[26].occluder.cull_mode = OccluderPolygon2D.CULL_COUNTER_CLOCKWISE
		5:
			occluders[24].occluder.closed = not occluders[24].occluder.closed
		6:
			occluders[48].occluder_light_mask = 2
		7:
			lights[4].shadow_item_cull_mask = 0
		8:
			occluders[72].visible = false
		9:
			occluders[96].free()
			occluders[96] = _occluder(Vector2(330, 120), _box(8))
		10:
			lights[5].position += Vector2(-7, 4)
		11:
			lights[0].texture_scale = 1.5
		12:
			lights[2].shadow_filter = Light2D.SHADOW_FILTER_PCF13
			lights[2].shadow_filter_smooth = 12.0
			lights[5].shadow_filter = Light2D.SHADOW_FILTER_CONTACT
		13:
			# More lights than the atlas had rows.
			for i in 12:
				lights.append(_light(Vector2(40 + i * 50, 180), Color(0.3, 0.3, 0.2), 64))
		14:
			RenderingServer.canvas_set_shadow_texture_size(1024)
		15:
			directional.rotation = 1.9
		16:
			lights[1].rotation = 1.3
			lights[3].offset = Vector2(-110, 40)
