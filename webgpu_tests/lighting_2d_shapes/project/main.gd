extends Node2D
# PointLight2D.shape, board task 540. Every case lights a white item in an otherwise black scene, so a pixel's grey level is the
# light's brightness there (the item is white, the canvas modulate black, the light white at energy 1, Add blend), and compares it
# with a formula written here from the property values alone. Prints "[SHAPES] <check> PASS|FAIL <detail>" and quits with the
# number of failures. Arguments after "--": shots=<dir> saves a screenshot per case; looks=<dir> saves the looks (shadows and normal maps).
# On the web (WebGPU) it hands the screenshots to the page instead (window.__shapes[name] = base64 PNG, window.__shapes_done = true,
# window.__shapes_failures), and webgpu_tests/lighting_2d_shapes/run_web.sh compares them with a native run's.

var failures := 0
var shots_dir := ""
var looks_dir := ""
var is_web := OS.has_feature("web")
var stage: Node2D
const SIZE := Vector2i(800, 600)
const TOL := 6.0 / 255.0   # Bilinear sampling of an 8 bit texture, away from edges.


func _ready() -> void:
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("shots="):
			shots_dir = arg.substr(6)
		elif arg.begins_with("looks="):
			looks_dir = arg.substr(6)
	if is_web:
		JavaScriptBridge.eval("window.__shapes = {}; window.__shapes_done = false;")
	var adapter := RenderingServer.get_video_adapter_name()
	print("[SHAPES] adapter %s, %s" % [adapter, RenderingServer.get_current_rendering_method()])
	await _run()
	print("[SHAPES] failures %d" % failures)
	if is_web:
		JavaScriptBridge.eval("window.__shapes_failures = %d; window.__shapes_done = true;" % failures)
		return
	get_tree().quit(failures)


func _check(check_name: String, ok: bool, detail: Variant = "") -> void:
	print("[SHAPES] %s %s %s" % [check_name, "PASS" if ok else "FAIL", detail])
	if not ok:
		failures += 1


func _frames(count := 4) -> void:
	for i in count:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw


# A fresh stage: a black canvas modulate and a white item as big as the window.
func _stage() -> void:
	if stage:
		stage.queue_free()
		await get_tree().process_frame
	stage = Node2D.new()
	add_child(stage)
	var modulate := CanvasModulate.new()
	modulate.color = Color.BLACK
	stage.add_child(modulate)
	var white := ColorRect.new()
	white.color = Color.WHITE
	white.size = Vector2(SIZE)
	stage.add_child(white)


func _light(shape: int, at: Vector2, props := {}) -> PointLight2D:
	var light := PointLight2D.new()
	light.shape = shape
	light.position = at
	for key in props:
		light.set(key, props[key])
	stage.add_child(light)
	return light


func _grab(shot_name := "") -> Image:
	await _frames()
	# The awaitable read: a synchronous one has no data yet on the web.
	var image: Image = await get_viewport().get_texture().get_image_awaitable()
	if is_web and shot_name != "":
		JavaScriptBridge.eval("window.__shapes['%s'] = '%s';" % [shot_name, Marshalls.raw_to_base64(image.save_png_to_buffer())])
	elif shots_dir != "" and shot_name != "":
		image.save_png(shots_dir.path_join(shot_name + ".png"))
	return image


func _level(image: Image, x: int, y: int) -> float:
	return image.get_pixel(x, y).r


func _curve(points: Array) -> Curve:
	var curve := Curve.new()
	for p: Vector2 in points:
		curve.add_point(p, 0, 0, Curve.TANGENT_LINEAR, Curve.TANGENT_LINEAR)
	return curve


func _smooth(x: float) -> float:
	x = clampf(x, 0.0, 1.0)
	return x * x * (3.0 - 2.0 * x)


# The largest difference between the image and expected.call(pixel centre) over a region, and where it is.
func _worst(image: Image, region: Rect2i, expected: Callable) -> Array:
	var worst := 0.0
	var at := Vector2i()
	for y in range(region.position.y, region.end.y):
		for x in range(region.position.x, region.end.x):
			var d := absf(_level(image, x, y) - float(expected.call(Vector2(x + 0.5, y + 0.5))))
			if d > worst:
				worst = d
				at = Vector2i(x, y)
	return [worst, at]


func _bounds(image: Image, threshold: float) -> Rect2i:
	var lo := Vector2i(SIZE)
	var hi := Vector2i(-1, -1)
	for y in SIZE.y:
		for x in SIZE.x:
			if _level(image, x, y) > threshold:
				lo = Vector2i(mini(lo.x, x), mini(lo.y, y))
				hi = Vector2i(maxi(hi.x, x), maxi(hi.y, y))
	return Rect2i(lo, hi - lo + Vector2i.ONE)


func _run() -> void:
	await _case_radial()
	await _case_radial_curve()
	await _case_spot()
	await _case_spot_rotated()
	await _case_rect_hard()
	await _case_rect_soft()
	await _case_line()
	await _case_offset_and_sizes()
	await _case_polygon()
	await _case_polygon_hard()
	await _case_polygon_edit()
	await _case_shadow()
	await _case_shared()
	await _case_legacy_texture()
	await _case_memory()
	if looks_dir != "":
		await _looks()


func _case_radial() -> void:
	await _stage()
	_light(PointLight2D.SHAPE_RADIAL, Vector2(400, 300), { "radius": 100, "inner_radius": 20 })
	var image := await _grab("radial")
	var centre := Vector2(400, 300)
	var expected := func(p: Vector2) -> float:
		var d := p.distance_to(centre)
		return 0.0 if d >= 100.0 else pow(1.0 - clampf((d - 20.0) / 80.0, 0.0, 1.0), 2.0)
	var worst := _worst(image, Rect2i(280, 180, 240, 240), expected)
	_check("radial falloff against the formula", worst[0] <= TOL, "worst %.1f/255 at %s" % [worst[0] * 255, worst[1]])
	# Brighter than a quarter: (1 - t)^2 > 0.25 up to t = 0.5, a radius of 20 + 40 = 60.
	var box := _bounds(image, 0.25)
	_check("radial footprint", absi(box.size.x - 120) <= 3 and absi(box.size.y - 120) <= 3 and absi(box.get_center().x - 400) <= 1, str(box))
	_check("radial centre is full", _level(image, 400, 300) > 0.98)


func _case_radial_curve() -> void:
	await _stage()
	_light(PointLight2D.SHAPE_RADIAL, Vector2(400, 300), { "radius": 120, "falloff": _curve([Vector2(0, 1), Vector2(1, 0)]) })
	var image := await _grab("radial_linear")
	var expected := func(p: Vector2) -> float:
		return maxf(0.0, 1.0 - p.distance_to(Vector2(400, 300)) / 120.0)
	var worst := _worst(image, Rect2i(260, 160, 280, 280), expected)
	_check("radial with a linear curve", worst[0] <= TOL, "worst %.1f/255 at %s" % [worst[0] * 255, worst[1]])


func _case_spot() -> void:
	await _stage()
	var apex := Vector2(250, 300)
	_light(PointLight2D.SHAPE_SPOT, apex, { "radius": 220, "cone_angle": 60, "cone_inner_angle": 30, "falloff": _curve([Vector2(0, 1), Vector2(1, 1)]) })
	var image := await _grab("spot")
	var worst := 0.0
	var at := Vector2()
	var lit_edge := 0.0
	for r in [60.0, 110.0, 160.0, 200.0]:
		for a10 in range(-450, 451, 5):
			var angle := deg_to_rad(a10 / 10.0)
			var pixel := Vector2i((apex + Vector2.from_angle(angle) * r).floor())
			var p := Vector2(pixel) + Vector2(0.5, 0.5) - apex
			var theta := absf(p.angle())
			var expected := 0.0 if p.length() >= 220.0 else _smooth((deg_to_rad(30.0) - theta) / deg_to_rad(15.0))
			var d := absf(_level(image, pixel.x, pixel.y) - expected)
			if d > worst:
				worst = d
				at = Vector2(r, a10 / 10.0)
	_check("spot angle and soft edge against the formula", worst <= 8.0 / 255.0, "worst %.1f/255 at radius, angle %s" % [worst * 255, at])
	_check("spot is dark behind its apex", _level(image, 200, 300) == 0.0 and _level(image, 249, 200) == 0.0)
	_check("spot reaches its radius on the axis", _level(image, 250 + 215, 300) > 0.9 and _level(image, 250 + 225, 300) == 0.0)


func _case_spot_rotated() -> void:
	await _stage()
	var apex := Vector2(400, 150)
	_light(PointLight2D.SHAPE_SPOT, apex, { "radius": 200, "cone_angle": 40, "cone_inner_angle": 40, "falloff": _curve([Vector2(0, 1), Vector2(1, 1)]), "rotation": PI / 2 })
	var image := await _grab("spot_down")
	_check("a rotated spot points the way the node does", _level(image, 400, 300) > 0.95 and _level(image, 400, 100) == 0.0 and _level(image, 600, 150) == 0.0, "down %.2f" % _level(image, 400, 300))
	# A hard edge: 20 degrees either side of straight down. At 100 px: 36.4 px from the axis. This light is 400 px across in a 224
	# texel texture, so the edge is blurred over about two pixels: look a few pixels either side of it.
	_check("a hard cone edge is where the angle puts it", _level(image, 400 + 32, 250) > 0.9 and _level(image, 400 + 41, 250) < 0.1, "%.2f %.2f" % [_level(image, 432, 250), _level(image, 441, 250)])


func _case_rect_hard() -> void:
	await _stage()
	_light(PointLight2D.SHAPE_RECT, Vector2(400, 300), { "size": Vector2(160, 80), "falloff_distance": 0 })
	var image := await _grab("rect_hard")
	var box := _bounds(image, 0.5)
	_check("rect extents", box == Rect2i(320, 260, 160, 80) or (absi(box.position.x - 320) <= 1 and absi(box.position.y - 260) <= 1 and absi(box.size.x - 160) <= 1 and absi(box.size.y - 80) <= 1), str(box))
	_check("rect is full inside and dark outside", _level(image, 400, 300) > 0.98 and _level(image, 330, 270) > 0.98 and _level(image, 310, 300) == 0.0 and _level(image, 400, 250) == 0.0)


func _case_rect_soft() -> void:
	await _stage()
	_light(PointLight2D.SHAPE_RECT, Vector2(400, 300), { "size": Vector2(160, 80), "falloff_distance": 30, "corner_radius": 20, "falloff": _curve([Vector2(0, 1), Vector2(1, 0)]) })
	var image := await _grab("rect_soft")
	var expected := func(p: Vector2) -> float:
		var q := (p - Vector2(400, 300)).abs() - Vector2(80 - 20, 40 - 20)
		var dist := Vector2(maxf(q.x, 0), maxf(q.y, 0)).length() + minf(maxf(q.x, q.y), 0.0) - 20.0
		return 1.0 if dist <= 0.0 else maxf(0.0, 1.0 - dist / 30.0)
	var worst := _worst(image, Rect2i(290, 230, 220, 140), expected)
	_check("rect with rounded corners and a fade", worst[0] <= TOL, "worst %.1f/255 at %s" % [worst[0] * 255, worst[1]])


func _case_line() -> void:
	await _stage()
	_light(PointLight2D.SHAPE_LINE, Vector2(400, 300), { "length": 300, "width": 40, "falloff": _curve([Vector2(0, 1), Vector2(1, 0)]) })
	var image := await _grab("line")
	var expected := func(p: Vector2) -> float:
		var q := p - Vector2(400, 300)
		var d := (q - Vector2(clampf(q.x, -130.0, 130.0), 0.0)).length()
		return maxf(0.0, 1.0 - d / 20.0)
	var worst := _worst(image, Rect2i(240, 270, 320, 60), expected)
	_check("line against the formula", worst[0] <= TOL, "worst %.1f/255 at %s" % [worst[0] * 255, worst[1]])
	var box := _bounds(image, 1.0 / 255.0)
	_check("line length and width", absi(box.size.x - 300) <= 2 and absi(box.size.y - 40) <= 2, str(box))
	# Turned a quarter, it stands up.
	stage.get_child(stage.get_child_count() - 1).rotation = PI / 2
	image = await _grab("line_up")
	box = _bounds(image, 1.0 / 255.0)
	_check("a rotated line stands up", absi(box.size.x - 40) <= 2 and absi(box.size.y - 300) <= 2, str(box))


func _case_offset_and_sizes() -> void:
	await _stage()
	var light := _light(PointLight2D.SHAPE_RADIAL, Vector2(400, 300), { "radius": 50, "offset": Vector2(100, 0) })
	var image := await _grab()
	var box := _bounds(image, 1.0 / 255.0)
	_check("offset moves the shape", absi(box.get_center().x - 500) <= 2 and absi(box.get_center().y - 300) <= 2, str(box))
	light.offset = Vector2.ZERO
	# Every texture size draws the same light to within the 8 bit steps of its own ramp.
	var levels := []
	for size in [PointLight2D.TEXTURE_SIZE_LOW, PointLight2D.TEXTURE_SIZE_MEDIUM, PointLight2D.TEXTURE_SIZE_HIGH]:
		light.radius = 300
		light.texture_size = size
		var shot := await _grab()
		levels.append(shot)
	var worst := 0.0
	for y in range(0, SIZE.y, 3):
		for x in range(100, 700, 3):
			var a := _level(levels[0], x, y)
			worst = maxf(worst, maxf(absf(a - _level(levels[1], x, y)), absf(a - _level(levels[2], x, y))))
	# The falloff has a point at its centre, which 4.7 pixel texels (Low, at this radius) round off by a few steps.
	_check("texture sizes agree for a smooth falloff", worst <= 8.0 / 255.0, "worst %.1f/255" % [worst * 255])


# Distance from p to the axis aligned rectangle with corners lo and hi: zero inside it.
func _rect_distance(p: Vector2, lo: Vector2, hi: Vector2) -> float:
	var d := (lo - p).max(p - hi).max(Vector2.ZERO)
	return d.length()


# A concave L, as the union of two rectangles so the formula never reads the outline: the distance to a union is the least of the
# distances to its parts. Every pixel is compared, except the texel wide antialiased band along the outline.
func _case_polygon() -> void:
	await _stage()
	var light := _light(PointLight2D.SHAPE_POLYGON, Vector2(400, 300), {
		"polygon": PackedVector2Array([Vector2(-80, -60), Vector2(0, -60), Vector2(0, 0), Vector2(80, 0), Vector2(80, 60), Vector2(-80, 60)]),
		"falloff_distance": 20,
		"falloff": _curve([Vector2(0, 1), Vector2(1, 0)]),
	})
	var image := await _grab("polygon")
	var worst := 0.0
	var at := Vector2i()
	var skipped := 0
	for y in range(220, 380):
		for x in range(300, 500):
			var p := Vector2(x + 0.5, y + 0.5) - Vector2(400, 300)
			var dist := minf(_rect_distance(p, Vector2(-80, -60), Vector2(0, 0)), _rect_distance(p, Vector2(-80, 0), Vector2(80, 60)))
			if dist > 0.0 and dist < 1.5:
				skipped += 1
				continue
			var expected := 1.0 if dist <= 0.0 else maxf(0.0, 1.0 - dist / 20.0)
			var d := absf(_level(image, x, y) - expected)
			if d > worst:
				worst = d
				at = Vector2i(x, y)
	_check("polygon (concave, with a fade) against the formula", worst <= TOL, "worst %.1f/255 at %s, %d edge pixels skipped" % [worst * 255, at, skipped])
	var box := _bounds(image, 1.0 / 255.0)
	_check("polygon footprint is the outline plus the fade", absi(box.size.x - 200) <= 3 and absi(box.size.y - 160) <= 3 and absi(box.get_center().x - 400) <= 2 and absi(box.get_center().y - 300) <= 2, str(box))
	_check("the notch of the L stays dark", _level(image, 400 - 20, 300 - 50) > 0.98 and _level(image, 400 + 60, 300 - 50) == 0.0)
	# The outline turns with the node.
	light.rotation = PI / 2
	image = await _grab("polygon_rotated")
	box = _bounds(image, 1.0 / 255.0)
	_check("a rotated polygon light turns with its node", absi(box.size.x - 160) <= 3 and absi(box.size.y - 200) <= 3, str(box))
	# The offset moves it, the node (and so a shadow's start) stays.
	light.rotation = 0
	light.offset = Vector2(100, 0)
	image = await _grab("polygon_offset")
	box = _bounds(image, 1.0 / 255.0)
	_check("offset moves a polygon light", absi(box.get_center().x - 500) <= 2 and absi(box.get_center().y - 300) <= 2, str(box))


# A triangle with no fade: its corners, and nothing past them.
func _case_polygon_hard() -> void:
	await _stage()
	_light(PointLight2D.SHAPE_POLYGON, Vector2(400, 300), { "polygon": PackedVector2Array([Vector2(-100, 60), Vector2(100, 60), Vector2(0, -80)]), "falloff_distance": 0 })
	var image := await _grab("polygon_hard")
	_check("a hard triangle is full inside and dark outside", _level(image, 400, 330) > 0.98 and _level(image, 400, 230) > 0.98 and _level(image, 330, 270) == 0.0 and _level(image, 400, 365) == 0.0 and _level(image, 290, 340) == 0.0)
	var box := _bounds(image, 0.5)
	_check("a hard triangle's extents", absi(box.size.x - 200) <= 2 and absi(box.size.y - 140) <= 2 and absi(box.position.y - 220) <= 1, str(box))
	# The area, by counting: half of base times height, 14,000 pixels.
	var sum := 0.0
	for y in SIZE.y:
		for x in SIZE.x:
			sum += _level(image, x, y)
	_check("a hard triangle's area", absf(sum - 14000.0) < 140.0, "%.0f pixels" % sum)


# Editing the points at run time remakes the light, as the gizmo does, and equal polygons share one texture wherever they are.
func _case_polygon_edit() -> void:
	await _stage()
	var triangle := PackedVector2Array([Vector2(-60, 40), Vector2(60, 40), Vector2(0, -60)])
	var a := _light(PointLight2D.SHAPE_POLYGON, Vector2(300, 300), { "polygon": triangle, "falloff_distance": 0 })
	var b := _light(PointLight2D.SHAPE_POLYGON, Vector2(520, 340), { "polygon": triangle, "falloff_distance": 0 })
	await _frames()
	_check("two lights with the same polygon share a texture, wherever they are", a.get_shape_texture() == b.get_shape_texture() and a.get_shape_texture() != null)
	var image := await _grab("polygon_two")
	_check("both are drawn where their nodes are", _level(image, 300, 320) > 0.98 and _level(image, 520, 360) > 0.98 and _level(image, 410, 320) == 0.0)
	# Dragging the top point to the right, which is what the editor handle does.
	triangle[2] = Vector2(50, -60)
	a.polygon = triangle
	image = await _grab("polygon_edited")
	_check("moving a point changes the light", _level(image, 300 + 40, 300 - 40) > 0.98 and _level(image, 300 - 40, 300 - 40) == 0.0, "%.2f %.2f" % [_level(image, 340, 260), _level(image, 260, 260)])
	_check("the edited light has its own texture", a.get_shape_texture() != b.get_shape_texture())
	# Fewer than three points light nothing.
	a.polygon = PackedVector2Array([Vector2(0, 0), Vector2(50, 50)])
	image = await _grab("polygon_empty")
	var sum := 0.0
	for y in range(200, 400):
		for x in range(200, 400):
			sum += _level(image, x, y)
	_check("a polygon of two points lights nothing", sum == 0.0, "%.1f" % sum)


func _case_shadow() -> void:
	await _stage()
	var light := _light(PointLight2D.SHAPE_RADIAL, Vector2(300, 300), { "radius": 250, "falloff": _curve([Vector2(0, 1), Vector2(1, 1)]) })
	var occluder := LightOccluder2D.new()
	var polygon := OccluderPolygon2D.new()
	polygon.polygon = PackedVector2Array([Vector2(-20, -20), Vector2(20, -20), Vector2(20, 20), Vector2(-20, 20)])
	occluder.occluder = polygon
	occluder.position = Vector2(400, 300)
	stage.add_child(occluder)
	var plain := await _grab()
	light.shadow_enabled = true
	var shadowed := await _grab("shadow")
	_check("a shaped light casts a shadow", _level(plain, 500, 300) > 0.9 and _level(shadowed, 500, 300) < 0.1 and _level(shadowed, 500, 380) > 0.8, "behind %.2f -> %.2f, beside %.2f" % [_level(plain, 500, 300), _level(shadowed, 500, 300), _level(shadowed, 500, 380)])


func _case_shared() -> void:
	await _stage()
	var a := _light(PointLight2D.SHAPE_SPOT, Vector2(200, 200), { "radius": 200, "cone_angle": 50 })
	var b := _light(PointLight2D.SHAPE_SPOT, Vector2(500, 400), { "radius": 350, "cone_angle": 50 })
	var c := _light(PointLight2D.SHAPE_SPOT, Vector2(500, 100), { "radius": 350, "cone_angle": 70 })
	await _frames()
	_check("lights of the same softness share a texture", a.get_shape_texture() == b.get_shape_texture() and a.get_shape_texture() != c.get_shape_texture())


func _case_legacy_texture() -> void:
	await _stage()
	var legacy: Node2D = load("res://legacy.gd").new()
	legacy.name = "Legacy"
	stage.add_child(legacy)
	var image := await _grab("legacy")
	var light: PointLight2D = legacy.get_child(0)
	_check("the default shape is the texture", light.shape == PointLight2D.SHAPE_TEXTURE and light.get_shape_texture() == null and image.get_pixel(300, 250).r > 0.5)


# Texture memory and the time to make a texture, as the renderer counts them (RenderingServer's texture memory, the whole engine's).
# Prints rows and checks that a hundred alike lights cost one texture, not a hundred.
func _case_memory() -> void:
	await _stage()
	await _frames(3)
	var rows := []
	for shape in [PointLight2D.SHAPE_RADIAL, PointLight2D.SHAPE_SPOT, PointLight2D.SHAPE_RECT, PointLight2D.SHAPE_LINE]:
		for size in [PointLight2D.TEXTURE_SIZE_LOW, PointLight2D.TEXTURE_SIZE_MEDIUM, PointLight2D.TEXTURE_SIZE_HIGH]:
			await _frames(8)
			var before := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED)
			var light := PointLight2D.new()
			light.shape = shape
			light.texture_size = size
			light.radius = 900
			light.size = Vector2(900, 540)
			light.length = 900
			light.width = 180
			var started := Time.get_ticks_usec()
			stage.add_child(light) # The texture is made as the light enters the tree.
			var texture := light.get_shape_texture()
			var usec := Time.get_ticks_usec() - started
			await _frames(8)
			var used := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED) - before
			rows.append("%s %s: %s texels, %.1f KiB as LA8, %.1f KiB more texture memory in the renderer (its light atlas holds a RGBA8 copy), %.2f ms to make" % [["radial", "spot", "rect", "line"][shape - 1], ["low", "medium", "high"][size], texture.get_size(), texture.get_size().x * texture.get_size().y * 2 / 1024.0, used / 1024.0, usec / 1000.0])
			light.free()
	for row in rows:
		print("[SHAPES] memory ", row)
	# A hundred lights of the same softness and any radius.
	var before := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED)
	var started := Time.get_ticks_usec()
	for i in 100:
		_light(PointLight2D.SHAPE_RADIAL, Vector2(i * 8, 300), { "radius": 600.0 + i * 4.0, "inner_radius": 0.0 })
	await _frames(4)
	var hundred := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED) - before
	print("[SHAPES] memory 100 radial lights of 100 radii: %.1f KiB, made in %.1f ms with their frame" % [hundred / 1024.0, (Time.get_ticks_usec() - started) / 1000.0])
	_check("a hundred alike lights share one texture", hundred < 2 * 256 * 256 * 4 * 1.4, "%.1f KiB" % (hundred / 1024.0))


# The looks: each shape over bricks with a normal map and a wall that shadows. Not checks.
func _brick_images() -> Array:
	var albedo := Image.create_empty(SIZE.x, SIZE.y, false, Image.FORMAT_RGBA8)
	var normal := Image.create_empty(SIZE.x, SIZE.y, false, Image.FORMAT_RGBA8)
	for y in SIZE.y:
		for x in SIZE.x:
			var row := y / 32
			var bx := (x + (row % 2) * 32) % 64
			var by := y % 32
			var edge := minf(minf(bx, 63 - bx), minf(by, 31 - by))
			var mortar := edge < 3
			var shade := 0.55 + 0.25 * sin(float(x * 7 + y * 13)) * 0.2 + 0.1 * float((row * 31 + (x + (row % 2) * 32) / 64 * 17) % 5) / 5.0
			albedo.set_pixel(x, y, Color(0.35, 0.33, 0.3) if mortar else Color(0.75 * shade + 0.2, 0.38 * shade + 0.1, 0.28 * shade + 0.08))
			# A bevelled brick: the surface tilts away from the middle near an edge.
			var n := Vector3(0, 0, 1)
			if edge < 6 and not mortar:
				var tilt := (6.0 - edge) / 6.0 * 0.8
				if bx < 6:
					n = Vector3(-tilt, 0, 1)
				elif bx > 57:
					n = Vector3(tilt, 0, 1)
				elif by < 6:
					n = Vector3(0, -tilt, 1)
				else:
					n = Vector3(0, tilt, 1)
			n = n.normalized()
			normal.set_pixel(x, y, Color(n.x * 0.5 + 0.5, n.y * 0.5 + 0.5, n.z * 0.5 + 0.5))
	return [albedo, normal]


func _looks() -> void:
	var images := _brick_images()
	var canvas_texture := CanvasTexture.new()
	canvas_texture.diffuse_texture = ImageTexture.create_from_image(images[0])
	canvas_texture.normal_texture = ImageTexture.create_from_image(images[1])
	var shapes := [
		["radial", PointLight2D.SHAPE_RADIAL, { "radius": 380, "inner_radius": 60 }, 0.0],
		["spot", PointLight2D.SHAPE_SPOT, { "radius": 600, "inner_radius": 120, "cone_angle": 55, "cone_inner_angle": 20 }, 0.0],
		["rect", PointLight2D.SHAPE_RECT, { "size": Vector2(120, 140), "falloff_distance": 260, "corner_radius": 25 }, 0.0],
		["line", PointLight2D.SHAPE_LINE, { "length": 640, "width": 300 }, -0.25],
	]
	for entry in shapes:
		await _stage()
		stage.get_child(1).queue_free()
		var wall := Sprite2D.new()
		wall.texture = canvas_texture
		wall.centered = false
		stage.add_child(wall)
		stage.get_child(0).color = Color(0.07, 0.07, 0.1)
		for pos in [Vector2(380, 240), Vector2(470, 370), Vector2(300, 440)]:
			var occluder := LightOccluder2D.new()
			var polygon := OccluderPolygon2D.new()
			polygon.polygon = PackedVector2Array([Vector2(-26, -26), Vector2(26, -26), Vector2(26, 26), Vector2(-26, 26)])
			occluder.occluder = polygon
			occluder.position = pos
			stage.add_child(occluder)
			var block := ColorRect.new()
			block.color = Color(0.12, 0.12, 0.14)
			block.size = Vector2(52, 52)
			block.position = pos - Vector2(26, 26)
			stage.add_child(block)
		var light := _light(entry[1], Vector2(170, 300), entry[2])
		light.rotation = entry[3]
		light.shadow_enabled = true
		light.shadow_filter = Light2D.SHADOW_FILTER_PCF5
		light.color = Color(1.0, 0.86, 0.62)
		light.energy = 2.0
		light.height = 60
		await _frames(6)
		(await get_viewport().get_texture().get_image_awaitable()).save_png(looks_dir.path_join("look_%s.png" % entry[0]))
