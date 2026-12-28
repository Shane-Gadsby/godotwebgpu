extends Node2D
# A HUD over a world that always moves. The HUD stays still for a few frames, then one thing about it changes, and the frame
# right after the change and a settled frame are saved. run.sh draws all of it twice, with and without canvas replay, and
# the pictures have to be identical. Prints "STEP <name>" before each change.
# Arguments after --: out=<folder>. In a web export (web.mjs) the pictures go to window.shots, and ?no_replay in the page's
# address turns replay off, as GODOT_NO_CANVAS_REPLAY=1 does natively.

const SETTLE := 5

var out := ""
var world_spin: Polygon2D
var hud: CanvasLayer
var panel: Panel
var style: StyleBoxFlat
var label: Label
var updated_texture: ImageTexture
var updated_rect: TextureRect
var region: Sprite2D
var region_texture: ImageTexture
var nine: NinePatchRect
var drawn: Node2D
var clip_box: Control
var time_rect: ColorRect
var shader_rect: ColorRect
var sub: SubViewport
var sub_square: Polygon2D
var canvas_texture: CanvasTexture
var view: Control
var raw_texture: RID
var raw_item: RID
var mesh_shape: Polygon2D
var group_child: ColorRect
var pair_first: CanvasTexture
var pair_second: ImageTexture
var extra: Array[Node] = []


func _image(p_size: int, p_a: Color, p_b: Color) -> Image:
	var image := Image.create(p_size, p_size, false, Image.FORMAT_RGBA8)
	for y in p_size:
		for x in p_size:
			image.set_pixel(x, y, p_a if ((x / 4) + (y / 4)) % 2 == 0 else p_b)
	return image


func _color_rect(p_parent: Node, p_position: Vector2, p_size: Vector2, p_color: Color) -> ColorRect:
	var rect := ColorRect.new()
	rect.position = p_position
	rect.size = p_size
	rect.color = p_color
	p_parent.add_child(rect)
	return rect


func _shader(p_code: String) -> ShaderMaterial:
	var shader := Shader.new()
	shader.code = "shader_type canvas_item;\n" + p_code
	var material := ShaderMaterial.new()
	material.shader = shader
	return material


func _build() -> void:
	world_spin = Polygon2D.new()
	world_spin.polygon = PackedVector2Array([Vector2(-40, -40), Vector2(40, -40), Vector2(0, 50)])
	world_spin.color = Color(0.2, 0.5, 0.9)
	world_spin.position = Vector2(560, 290)
	add_child(world_spin)

	hud = CanvasLayer.new()
	add_child(hud)

	panel = Panel.new()
	panel.position = Vector2(10, 10)
	panel.size = Vector2(200, 80)
	style = StyleBoxFlat.new()
	style.bg_color = Color(0.3, 0.2, 0.4)
	style.set_corner_radius_all(12)
	style.set_border_width_all(2)
	panel.add_theme_stylebox_override("panel", style)
	hud.add_child(panel)
	label = Label.new()
	label.position = Vector2(20, 20)
	label.text = "Health 100  Ammo 42\nThe quick brown fox"
	hud.add_child(label)

	updated_texture = ImageTexture.create_from_image(_image(32, Color.RED, Color.YELLOW))
	updated_rect = TextureRect.new()
	updated_rect.texture = updated_texture
	updated_rect.position = Vector2(230, 10)
	hud.add_child(updated_rect)

	# A region of a texture: the texture's size is baked into the instance data.
	region_texture = ImageTexture.create_from_image(_image(32, Color.GREEN, Color.BLUE))
	region = Sprite2D.new()
	region.texture = region_texture
	region.centered = false
	region.region_enabled = true
	region.region_rect = Rect2(0, 0, 24, 24)
	region.position = Vector2(280, 10)
	hud.add_child(region)

	nine = NinePatchRect.new()
	nine.texture = ImageTexture.create_from_image(_image(24, Color.WHITE, Color.DIM_GRAY))
	nine.patch_margin_left = 8
	nine.patch_margin_right = 8
	nine.patch_margin_top = 8
	nine.patch_margin_bottom = 8
	nine.position = Vector2(320, 10)
	nine.size = Vector2(90, 50)
	hud.add_child(nine)

	drawn = Node2D.new()
	drawn.position = Vector2(430, 10)
	var state := {"sliced": false}
	drawn.set_meta("state", state)
	drawn.draw.connect(func() -> void:
		drawn.draw_line(Vector2(0, 0), Vector2(80, 30), Color.WHITE)
		drawn.draw_primitive(PackedVector2Array([Vector2(0, 40), Vector2(30, 40), Vector2(15, 70)]), PackedColorArray([Color.RED, Color.GREEN, Color.BLUE]), PackedVector2Array())
		for i in 5:
			drawn.draw_colored_polygon(PackedVector2Array([Vector2(40 + i * 14, 40), Vector2(50 + i * 14, 40), Vector2(45 + i * 14, 60)]), Color(0.2 * i, 0.8, 0.4))
		if state.sliced:
			drawn.draw_animation_slice(0.2, 0.0, 0.1)
			drawn.draw_rect(Rect2(90, 0, 20, 20), Color.ORANGE)
			drawn.draw_end_animation()
	)
	hud.add_child(drawn)

	clip_box = Control.new()
	clip_box.position = Vector2(10, 110)
	clip_box.size = Vector2(100, 40)
	clip_box.clip_contents = true
	hud.add_child(clip_box)
	_color_rect(clip_box, Vector2(20, 10), Vector2(200, 100), Color(0.9, 0.6, 0.1))

	time_rect = _color_rect(hud, Vector2(130, 110), Vector2(50, 40), Color.WHITE)
	shader_rect = _color_rect(hud, Vector2(190, 110), Vector2(50, 40), Color.WHITE)
	shader_rect.material = _shader("uniform vec4 tint : source_color = vec4(1.0, 0.0, 0.0, 1.0);\nvoid fragment() { COLOR = tint; }")

	# Two textures side by side in one batch (task 916), the second one and the first one's filter changed behind their RIDs
	# with nothing redrawn: a replay has to check every texture of a batch.
	var fine := Image.create(128, 128, false, Image.FORMAT_RGBA8)
	for y in 128:
		for x in 128:
			fine.set_pixel(x, y, Color.WHITE if (x + y) % 2 == 0 else Color.DARK_RED)
	fine.generate_mipmaps()
	pair_first = CanvasTexture.new()
	pair_first.diffuse_texture = ImageTexture.create_from_image(fine)
	pair_second = ImageTexture.create_from_image(_image(32, Color.TEAL, Color.GOLD))
	var pair := Node2D.new()
	pair.position = Vector2(480, 100)
	pair.draw.connect(func() -> void:
		pair.draw_texture_rect(pair_first, Rect2(0, 0, 21, 21), false)
		pair.draw_texture_rect_region(pair_second, Rect2(24, 0, 32, 32), Rect2(0, 0, 24, 24)))
	hud.add_child(pair)

	sub = SubViewport.new()
	sub.size = Vector2i(64, 64)
	sub.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(sub)
	sub_square = Polygon2D.new()
	sub_square.polygon = PackedVector2Array([Vector2(-20, -8), Vector2(20, -8), Vector2(20, 8), Vector2(-20, 8)])
	sub_square.position = Vector2(32, 32)
	sub.add_child(sub_square)
	var screen := TextureRect.new()
	screen.texture = sub.get_texture()
	screen.position = Vector2(250, 100)
	hud.add_child(screen)

	canvas_texture = CanvasTexture.new()
	canvas_texture.diffuse_texture = ImageTexture.create_from_image(_image(32, Color.CYAN, Color.MAGENTA))
	var canvas_rect := TextureRect.new()
	canvas_rect.texture = canvas_texture
	canvas_rect.position = Vector2(330, 100)
	canvas_rect.name = "CanvasRect"
	hud.add_child(canvas_rect)

	# Drawn through the server, so nothing redraws the item when the texture behind the RID changes size.
	raw_texture = RenderingServer.texture_2d_create(_image(32, Color.ORANGE, Color.PURPLE))
	raw_item = RenderingServer.canvas_item_create()
	RenderingServer.canvas_item_set_parent(raw_item, hud.get_canvas())
	RenderingServer.canvas_item_add_texture_rect_region(raw_item, Rect2(400, 100, 48, 48), raw_texture, Rect2(0, 0, 24, 24))

	var group := CanvasGroup.new() # Its rectangle is worked out from its children every frame.
	group.self_modulate = Color(1, 1, 1, 0.7)
	hud.add_child(group)
	_color_rect(group, Vector2(540, 20), Vector2(40, 40), Color.RED)
	group_child = _color_rect(group, Vector2(560, 40), Vector2(40, 40), Color.GREEN)

	mesh_shape = Polygon2D.new() # Drawn as a mesh.
	mesh_shape.polygon = PackedVector2Array([Vector2(0, 0), Vector2(50, 0), Vector2(25, 40)])
	mesh_shape.position = Vector2(470, 100)
	hud.add_child(mesh_shape)

	if ClassDB.class_exists("HtmlView"):
		view = ClassDB.instantiate("HtmlView")
		view.position = Vector2(10, 170)
		view.size = Vector2(300, 120)
		hud.add_child(view)
		view.call("load_html_string", "<body style='margin:0;background:#223'><div id=a style='color:white;font:16px sans-serif;opacity:.8;border-radius:8px;background:#456;padding:8px'>HTML <b>HUD</b> text</div></body>")


func _steps() -> Array:
	return [
		["still", func() -> void: pass],
		["move", func() -> void: label.position += Vector2(3, 2)],
		["modulate", func() -> void: label.modulate = Color(1, 0.5, 0.5)],
		["self_modulate", func() -> void: panel.self_modulate = Color(0.5, 1, 0.5)],
		["text", func() -> void: label.text = "Health 99  Ammo 41\nJumps over the dog"],
		["stylebox", func() -> void: style.bg_color = Color(0.1, 0.4, 0.2)],
		["hide", func() -> void: nine.visible = false],
		["show", func() -> void: nine.visible = true],
		["reorder", func() -> void:
			var cover := _color_rect(hud, Vector2(20, 20), Vector2(80, 30), Color(0, 0, 0, 0.7))
			extra.append(cover)],
		["reorder_back", func() -> void: hud.move_child(extra[0], 0)],
		["free", func() -> void:
			extra[0].free()
			extra.clear()],
		["clip", func() -> void: clip_box.size = Vector2(60, 25)],
		["texture_update", func() -> void: updated_texture.update(_image(32, Color.BLUE, Color.WHITE))],
		["texture_resize", func() -> void: region_texture.set_image(_image(64, Color.GREEN, Color.BLUE))],
		["texture_swap", func() -> void: updated_rect.texture = ImageTexture.create_from_image(_image(32, Color.BLACK, Color.WHITE))],
		["canvas_texture_diffuse", func() -> void: canvas_texture.diffuse_texture = ImageTexture.create_from_image(_image(16, Color.WHITE, Color.RED))],
		["texture_replace", func() -> void:
			RenderingServer.texture_replace(raw_texture, RenderingServer.texture_2d_create(_image(64, Color.ORANGE, Color.PURPLE)))],
		["pair_update", func() -> void: pair_second.update(_image(32, Color.NAVY_BLUE, Color.PINK))],
		["pair_resize", func() -> void: pair_second.set_image(_image(64, Color.NAVY_BLUE, Color.PINK))],
		["pair_filter", func() -> void: pair_first.texture_filter = CanvasItem.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS],
		["group_grow", func() -> void: group_child.position += Vector2(20, 25)],
		["group_shrink", func() -> void: group_child.position -= Vector2(15, 20)],
		["mesh_move", func() -> void: mesh_shape.position.x += 20],
		["mesh_shape", func() -> void: mesh_shape.polygon = PackedVector2Array([Vector2(0, 0), Vector2(70, 10), Vector2(10, 60)])],
		["texture_filter", func() -> void: canvas_texture.texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST],
		["viewport_texture", func() -> void: sub_square.rotation += 0.7],
		["uniform", func() -> void: shader_rect.material.set_shader_parameter("tint", Color(0, 1, 1))],
		["shader_code", func() -> void: shader_rect.material.shader.code = "shader_type canvas_item;\nrender_mode blend_add;\nvoid fragment() { COLOR = vec4(0.3, 0.3, 0.0, 1.0); }"],
		["material", func() -> void: label.material = _shader("void vertex() { VERTEX.x += 7.0; }")],
		["material_off", func() -> void: label.material = null],
		["shader_time", func() -> void: time_rect.material = _shader("void fragment() { COLOR = vec4(fract(TIME * 1.7), 0.5, 0.5, 1.0); }")],
		["canvas_transform", func() -> void: hud.offset = Vector2(5, 3)],
		["default_filter", func() -> void: get_viewport().canvas_item_default_texture_filter = Viewport.DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_NEAREST],
		["light", func() -> void:
			var light := PointLight2D.new()
			light.texture = ImageTexture.create_from_image(_image(64, Color.WHITE, Color.WHITE))
			light.position = Vector2(100, 60)
			light.range_layer_min = -512
			light.range_layer_max = 512
			light.energy = 1.5
			add_child(light)
			extra.append(light)],
		["light_move", func() -> void: extra[0].position += Vector2(80, 30)],
		["light_off", func() -> void:
			extra[0].free()
			extra.clear()],
		["html", func() -> void:
			if view:
				view.call("load_html_string", "<body style='margin:0;background:#322'><div style='color:yellow;font:18px sans-serif'>changed page</div></body>")],
		["animation_slice", func() -> void:
			drawn.get_meta("state").sliced = true
			drawn.queue_redraw()],
		["after_slice", func() -> void:
			drawn.get_meta("state").sliced = false
			drawn.queue_redraw()],
	]


# A HUD that changes all the time stops being looked at for a while (task 1161): every frame, then every other frame,
# where each recording would be kept and never drawn again. run.sh counts, between the PHASE lines, how often it was looked
# at, and checks that it is replayed again once it stays still.
func _restless(p_number: int) -> void:
	var at := label.position
	for every in [1, 2]:
		print("PHASE restless%d" % every)
		for i in 120:
			if i % every == 0:
				label.position = at + Vector2((i / every) % 2 * 4, 0) # Back and forth.
			await get_tree().process_frame
		await _save("%02d_restless%d" % [p_number, every])
	print("PHASE stopped")
	label.position = at + Vector2(6, 6)
	await _save("%02d_stopped_first" % p_number)
	for i in 90:
		await get_tree().process_frame
	print("PHASE still")
	for i in 30:
		await get_tree().process_frame
	await _save("%02d_stopped_settled" % p_number)


func _save(p_name: String) -> void:
	await RenderingServer.frame_post_draw
	var image := get_viewport().get_texture().get_image()
	if OS.has_feature("web"):
		_blank_clocked(image)
		JavaScriptBridge.eval("window.shots.push(['%s', '%s'])" % [p_name, Marshalls.raw_to_base64(image.save_png_to_buffer())])
	else:
		image.save_png(out.path_join(p_name + ".png"))


# What a browser run draws by the clock is not the same from one load of the page to the next (the engine draws a varying
# number of frames while it starts): those two rects are painted over, and the first one's colour printed so that run.sh
# can see that TIME still moved it in replayed frames.
func _blank_clocked(p_image: Image) -> void:
	if time_rect.material:
		var rect := Rect2i(time_rect.get_global_transform_with_canvas() * Rect2(Vector2.ZERO, time_rect.size))
		print("TIME_PIXEL ", p_image.get_pixelv(rect.get_center()).r8)
		p_image.fill_rect(rect, Color.BLACK)
	if drawn.get_meta("state").sliced:
		p_image.fill_rect(Rect2i(drawn.get_global_transform_with_canvas() * Rect2(90, 0, 20, 20)), Color.BLACK)


func _process(_delta: float) -> void:
	if world_spin:
		world_spin.rotation += 0.05


func _ready() -> void:
	for argument in OS.get_cmdline_user_args():
		if argument.begins_with("out="):
			out = argument.substr(4)
	if OS.has_feature("web"):
		# Read at the first canvas drawn, which is after this.
		OS.set_environment("GODOT_CANVAS_WORK_LOG", "1")
		if str(JavaScriptBridge.eval("location.search")).contains("no_replay"):
			OS.set_environment("GODOT_NO_CANVAS_REPLAY", "1")
		JavaScriptBridge.eval("window.shots = []")
	_build()
	for i in 20:
		await get_tree().process_frame
	var number := 0
	for step in _steps():
		for i in SETTLE:
			await get_tree().process_frame
		print("STEP ", step[0])
		step[1].call()
		await _save("%02d_%s_first" % [number, step[0]])
		for i in SETTLE:
			await get_tree().process_frame
		await _save("%02d_%s_settled" % [number, step[0]])
		number += 1
	await _restless(number)
	print("DONE")
	RenderingServer.free_rid(raw_item)
	RenderingServer.free_rid(raw_texture)
	if not OS.has_feature("web"):
		get_tree().quit()
