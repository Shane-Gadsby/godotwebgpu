extends Node

# Texture updates in the Compatibility renderer (board task 883). Modes (URL ?mode= on the web, -- mode= natively):
#   check   draws each kind of texture after updates and compares the pixels with what was uploaded ("GLTEX ok|FAIL", md5).
#   counts  updates one texture a frame and prints the GL calls of a frame (web, counted by the page).
#   bench   times update() and the frame with one texture updated every frame (mode=bench, kind=256|1024|2048|...).

var failures := 0
var web := OS.has_feature("web")


func _ready() -> void:
	var args := {}
	if web:
		for pair in str(JavaScriptBridge.eval("location.search.substring(1)")).split("&", false):
			var kv := pair.split("=")
			args[kv[0]] = kv[1] if kv.size() > 1 else ""
	for a in OS.get_cmdline_user_args():
		var kv := a.split("=")
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	match args.get("mode", "check"):
		"check":
			await _check()
			print("GLTEX done, %d failed" % failures)
		"counts":
			await _counts()
			print("GLTEX done")
		"bench":
			await _bench(args.get("kind", "1024"))
	get_tree().quit()


func _frames(n: int) -> void:
	for i in n:
		await RenderingServer.frame_post_draw


# Every texel differs between neighbours, and the two seeds differ everywhere.
func _pattern(w: int, h: int, format: int, seed: int) -> Image:
	var data := PackedByteArray()
	data.resize(w * h * 4)
	var i := 0
	for y in h:
		for x in w:
			data[i] = (x * 7 + seed * 91) & 255
			data[i + 1] = (y * 5 + seed * 53) & 255
			data[i + 2] = ((x ^ y) * 3 + seed * 17) & 255
			data[i + 3] = 255
			i += 4
	var img := Image.create_from_data(w, h, false, Image.FORMAT_RGBA8, data)
	if format != Image.FORMAT_RGBA8:
		img.convert(format)
	return img


# RGBA8 with every mip level in its own color.
func _mip_image(size: int, seed: int) -> Image:
	var data := PackedByteArray()
	var level := 0
	var s := size
	while true:
		var color := _mip_color(level, seed)
		var bytes := PackedByteArray([color.r8, color.g8, color.b8, 255])
		for i in s * s:
			data.append_array(bytes)
		if s == 1:
			break
		s >>= 1
		level += 1
	return Image.create_from_data(size, size, true, Image.FORMAT_RGBA8, data)


func _mip_color(level: int, seed: int) -> Color:
	return Color8((level * 37 + seed * 80) & 255, (level * 71 + 40) & 255, (seed * 110 + 20) & 255)


# DXT1 blocks of one color each (both endpoints the same, every index 0).
func _dxt_image(size: int, seed: int) -> Image:
	var data := PackedByteArray()
	var blocks := size / 4
	for y in blocks:
		for x in blocks:
			var c := (((x + seed * 9) & 31) << 11) | (((y * 3 + seed * 21) & 63) << 5) | ((seed * 13) & 31)
			data.append_array(PackedByteArray([c & 255, c >> 8, c & 255, c >> 8, 0, 0, 0, 0]))
	return Image.create_from_data(size, size, false, Image.FORMAT_DXT1, data)


func _viewport(size: Vector2i) -> SubViewport:
	var vp := SubViewport.new()
	vp.size = size
	vp.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	vp.render_target_clear_mode = SubViewport.CLEAR_MODE_ALWAYS
	add_child(vp)
	return vp


func _rect(vp: SubViewport, texture: Texture2D, size: Vector2, filter: int, material: Material = null) -> TextureRect:
	var rect := TextureRect.new()
	rect.texture = texture
	rect.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	rect.size = size
	rect.texture_filter = filter
	rect.material = material
	vp.add_child(rect)
	return rect


func _report(name: String, got: Image, want: Image) -> void:
	got.convert(Image.FORMAT_RGBA8)
	var ok := true
	if want != null:
		var expected: Image = want.duplicate()
		if expected.is_compressed():
			expected.decompress()
		expected.clear_mipmaps()
		expected.convert(Image.FORMAT_RGBA8)
		var a := got.get_data()
		var b := expected.get_data()
		ok = a.size() == b.size()
		var i := 0
		while ok and i < a.size():
			# Alpha is what the viewport blends, not what was uploaded. 565 and 10 bit paths may differ by a step or so.
			if i % 4 != 3 and absi(a[i] - b[i]) > 3:
				ok = false
				print("GLTEX diff %s at %d: %d want %d" % [name, i, a[i], b[i]])
			i += 1
	var md5 := HashingContext.new()
	md5.start(HashingContext.HASH_MD5)
	md5.update(got.get_data())
	print("GLTEX %s %s %s" % ["ok" if ok else "FAIL", name, md5.finish().hex_encode()])
	failures += 0 if ok else 1


# Draws the texture 1:1 after each of several updates, then compares with the last one.
func _check_2d(name: String, w: int, h: int, images: Array, filter := CanvasItem.TEXTURE_FILTER_NEAREST) -> void:
	var texture := ImageTexture.create_from_image(images[0])
	var vp := _viewport(Vector2i(w, h))
	_rect(vp, texture, Vector2(w, h), filter)
	await _frames(2)
	for i in range(1, images.size()):
		texture.update(images[i])
		await _frames(2)
	await _frames(1)
	_report(name, vp.get_texture().get_image(), images[-1])
	vp.queue_free()


func _check_mips() -> void:
	var texture := ImageTexture.create_from_image(_mip_image(64, 0))
	var full := _viewport(Vector2i(64, 64))
	_rect(full, texture, Vector2(64, 64), CanvasItem.TEXTURE_FILTER_NEAREST_WITH_MIPMAPS)
	var quarter := _viewport(Vector2i(16, 16))
	_rect(quarter, texture, Vector2(16, 16), CanvasItem.TEXTURE_FILTER_NEAREST_WITH_MIPMAPS)
	await _frames(2)
	for seed in [1, 2]:
		texture.update(_mip_image(64, seed))
		await _frames(3)
	for pair in [[full, 0, 64], [quarter, 2, 16]]:
		var want := Image.create(pair[2], pair[2], false, Image.FORMAT_RGBA8)
		want.fill(_mip_color(pair[1], 2))
		_report("mip_level%d" % pair[1], pair[0].get_texture().get_image(), want)
		pair[0].queue_free()


# A different size through the server, which the Compatibility renderer takes: the storage must be made again.
func _check_resize() -> void:
	var rid := RenderingServer.texture_2d_create(_pattern(32, 32, Image.FORMAT_RGBA8, 0))
	var vp := _viewport(Vector2i(64, 64))
	var item := Node2D.new()
	item.texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST
	vp.add_child(item)
	RenderingServer.canvas_item_add_texture_rect(item.get_canvas_item(), Rect2(0, 0, 64, 64), rid)
	await _frames(2)
	for step in [[64, 1], [64, 2]]:
		RenderingServer.texture_2d_update(rid, _pattern(step[0], step[0], Image.FORMAT_RGBA8, step[1]), 0)
		await _frames(2)
	_report("resized_by_server", vp.get_texture().get_image(), _pattern(64, 64, Image.FORMAT_RGBA8, 2))
	vp.queue_free()
	await _frames(1)
	RenderingServer.free_rid(rid)


func _layer_material(type: String, lookup: String) -> ShaderMaterial:
	var shader := Shader.new()
	shader.code = "shader_type canvas_item;\nuniform %s tex : filter_nearest;\nuniform int face;\nvoid fragment() {\n\t%s\n}\n" % [type, lookup]
	var material := ShaderMaterial.new()
	material.shader = shader
	return material


func _check_layers(cube: bool) -> void:
	var images: Array[Image] = []
	for i in 6:
		images.append(_pattern(32, 32, Image.FORMAT_RGBA8, i))
	var texture: ImageTextureLayered = Cubemap.new() if cube else Texture2DArray.new()
	texture.create_from_images(images)
	var vp := _viewport(Vector2i(32 * 6, 32))
	var white := ImageTexture.create_from_image(_pattern(32, 32, Image.FORMAT_RGBA8, 0))
	for face in 6:
		# A direction into the middle of each face.
		var lookup := "vec2 p = UV * 1.6 - 0.8;\n\tvec3 d = face == 0 ? vec3(1.0, -p.y, -p.x) : face == 1 ? vec3(-1.0, -p.y, p.x) : face == 2 ? vec3(p.x, 1.0, p.y) : face == 3 ? vec3(p.x, -1.0, -p.y) : face == 4 ? vec3(p.x, -p.y, 1.0) : vec3(-p.x, -p.y, -1.0);\n\tCOLOR = texture(tex, d);" if cube else "COLOR = texture(tex, vec3(UV, float(face)));"
		var material := _layer_material("samplerCube" if cube else "sampler2DArray", lookup)
		material.set_shader_parameter("tex", texture)
		material.set_shader_parameter("face", face)
		_rect(vp, white, Vector2(32, 32), CanvasItem.TEXTURE_FILTER_NEAREST, material).position.x = 32 * face
	await _frames(3)
	var before := vp.get_texture().get_image()
	var want := Image.create(32 * 6, 32, false, Image.FORMAT_RGBA8)
	for i in 6:
		var layer := _pattern(32, 32, Image.FORMAT_RGBA8, i + 7)
		texture.update_layer(layer, i)
		want.blit_rect(layer, Rect2i(0, 0, 32, 32), Vector2i(32 * i, 0))
	await _frames(3)
	var after := vp.get_texture().get_image()
	if before.get_data() == after.get_data():
		print("GLTEX FAIL the layers did not change")
		failures += 1
	# A cube face is turned and stretched by the lookup, so only the array is compared texel by texel.
	_report("cubemap" if cube else "array", after, null if cube else want)
	vp.queue_free()


# A 3D texture, a slice to a rect.
func _check_3d() -> void:
	var slices: Array[Image] = []
	for i in 4:
		slices.append(_pattern(32, 32, Image.FORMAT_RGBA8, i))
	var texture := ImageTexture3D.new()
	texture.create(Image.FORMAT_RGBA8, 32, 32, 4, false, slices)
	var vp := _viewport(Vector2i(32 * 4, 32))
	var white := ImageTexture.create_from_image(_pattern(32, 32, Image.FORMAT_RGBA8, 0))
	for i in 4:
		var material := _layer_material("sampler3D", "COLOR = texture(tex, vec3(UV, (float(face) + 0.5) / 4.0));")
		material.set_shader_parameter("tex", texture)
		material.set_shader_parameter("face", i)
		_rect(vp, white, Vector2(32, 32), CanvasItem.TEXTURE_FILTER_NEAREST, material).position.x = 32 * i
	await _frames(3)
	var want := Image.create(32 * 4, 32, false, Image.FORMAT_RGBA8)
	for i in 4:
		slices[i] = _pattern(32, 32, Image.FORMAT_RGBA8, i + 5)
		want.blit_rect(slices[i], Rect2i(0, 0, 32, 32), Vector2i(32 * i, 0))
	texture.update(slices)
	await _frames(3)
	_report("texture_3d", vp.get_texture().get_image(), want)
	vp.queue_free()


func _check() -> void:
	for size in [256, 1024, 2048]:
		await _check_2d("rgba8_%d" % size, size, size, [_pattern(size, size, Image.FORMAT_RGBA8, 0), _pattern(size, size, Image.FORMAT_RGBA8, 1), _pattern(size, size, Image.FORMAT_RGBA8, 2)])
	for format in [["rgb8", Image.FORMAT_RGB8], ["l8", Image.FORMAT_L8], ["la8", Image.FORMAT_LA8], ["rgbah", Image.FORMAT_RGBAH], ["rgb565", Image.FORMAT_RGB565]]:
		await _check_2d(format[0], 66, 34, [_pattern(66, 34, format[1], 0), _pattern(66, 34, format[1], 1), _pattern(66, 34, format[1], 2)])
	await _check_2d("dxt1", 64, 64, [_dxt_image(64, 0), _dxt_image(64, 1), _dxt_image(64, 2)])
	await _check_2d("linear_then_update", 64, 64, [_pattern(64, 64, Image.FORMAT_RGBA8, 0), _pattern(64, 64, Image.FORMAT_RGBA8, 1)], CanvasItem.TEXTURE_FILTER_LINEAR)
	await _check_mips()
	await _check_resize()
	await _check_layers(false)
	await _check_layers(true)
	await _check_3d()


# Something that changes a texture every frame. Returns what to call for frame i.
func _animate(kind: String) -> Callable:
	var size := 256
	var texture: Texture2D
	var update := Callable()
	if kind.is_valid_int() or kind == "mips256":
		size = 256 if kind == "mips256" else kind.to_int()
		var images: Array[Image] = []
		for seed in 2:
			images.append(_mip_image(size, seed) if kind == "mips256" else _pattern(size, size, Image.FORMAT_RGBA8, seed))
		var image_texture := ImageTexture.create_from_image(images[0])
		texture = image_texture
		update = func(i: int) -> void: image_texture.update(images[i % 2])
	elif kind == "viewport":
		var source := _viewport(Vector2i(size, size))
		var mover := ColorRect.new()
		mover.size = Vector2(32, 32)
		source.add_child(mover)
		texture = source.get_texture()
		update = func(i: int) -> void: mover.position.x = i % 200
	elif kind == "animated":
		var animated := AnimatedTexture.new()
		animated.frames = 2
		for seed in 2:
			animated.set_frame_texture(seed, ImageTexture.create_from_image(_pattern(size, size, Image.FORMAT_RGBA8, seed)))
			animated.set_frame_duration(seed, 0.001)
		texture = animated
		update = func(_i: int) -> void: pass
	elif kind == "still":
		texture = ImageTexture.create_from_image(_pattern(size, size, Image.FORMAT_RGBA8, 0))
		update = func(_i: int) -> void: pass
	var rect := TextureRect.new()
	rect.texture = texture
	rect.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	rect.size = Vector2(256, 256)
	add_child(rect)
	return update


func _clear() -> void:
	for child in get_children():
		child.queue_free()
	await _frames(2)


func _counts() -> void:
	for kind in ["still", "256", "1024", "2048", "mips256", "viewport", "animated"]:
		var update := _animate(kind)
		for i in 4:
			update.call(i)
			await _frames(1)
		if web:
			JavaScriptBridge.eval("window.glTake()")
		for i in 20:
			update.call(i)
			await _frames(1)
		var calls := str(JavaScriptBridge.eval("JSON.stringify(window.glTake())")) if web else "{}"
		print("GLTEX counts %s %s" % [kind, calls])
		await _clear()


func _bench(kind: String) -> void:
	var update := _animate(kind)
	for i in 60:
		update.call(i)
		await _frames(1)
	if web:
		JavaScriptBridge.eval("window.glFrameStart()")
	var n := 600
	var usec := PackedInt64Array()
	var start := Time.get_ticks_usec()
	for i in n:
		var t := Time.get_ticks_usec()
		update.call(i)
		usec.append(Time.get_ticks_usec() - t)
		await _frames(1)
	var frame_ms := (Time.get_ticks_usec() - start) / 1000.0 / n
	var total := 0
	for u in usec:
		total += u
	var out := {"update_ms": total / 1000.0 / n, "frame_ms": frame_ms}
	if web:
		out["busy_ms"] = float(str(JavaScriptBridge.eval("window.glFrameTake()")))
	print("GLBENCH " + JSON.stringify(out))
