# More than 15 lights on one item (rendering/2d/lighting/tiled_lights, task 918), picked by the page's query (or
# `-- key=value`): lights=<N> (16, 32, 64), tiled=0|1, shot=<png>, and layers=<K> for timing: K backgrounds on top of
# one another, so that the lit pixels weigh more.
# A background under all N lights, a normal mapped sprite, a sprite with a light() function and one with its own light
# mask, each crowded, then small sprites which few lights reach (they keep the per item path). Among the lights: shadows,
# Subtract and Mix blends and a shadow cull mask, and two more lights which the background does not answer to: an item
# cull mask and a z range.
extends Node2D

var query := {}


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	if OS.has_feature("web"):
		args = PackedStringArray(str(JavaScriptBridge.eval("location.search.slice(1)")).split("&", false))
	for a in args:
		var kv := a.split("=")
		query[kv[0]] = kv[1] if kv.size() > 1 else "1"
	ProjectSettings.set_setting("rendering/2d/lighting/tiled_lights", query.get("tiled", "1") == "1")
	_build(int(query.get("lights", "32")))

	for i in 12:
		await RenderingServer.frame_post_draw
	var draws := RenderingServer.viewport_get_render_info(get_viewport().get_viewport_rid(), RenderingServer.VIEWPORT_RENDER_INFO_TYPE_CANVAS, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME)
	var dropped := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_CANVAS_LIGHTS_DROPPED_IN_FRAME)
	print("[TILED] ready draws=%d dropped=%d" % [draws, dropped])
	if query.has("shot"):
		get_viewport().get_texture().get_image().save_png(query["shot"])
		get_tree().quit()


func _texture(size: int, color_at: Callable) -> ImageTexture:
	var image := Image.create(size, size, false, Image.FORMAT_RGBA8)
	for y in size:
		for x in size:
			image.set_pixel(x, y, color_at.call((Vector2(x, y) + Vector2(0.5, 0.5)) / size * 2.0 - Vector2.ONE))
	return ImageTexture.create_from_image(image)


func _sprite(texture: Texture2D, at: Vector2, size: Vector2) -> Sprite2D:
	var sprite := Sprite2D.new()
	sprite.texture = texture
	sprite.centered = false
	sprite.position = at
	sprite.scale = size / texture.get_size()
	add_child(sprite)
	return sprite


func _build(count: int) -> void:
	var dark := CanvasModulate.new()
	dark.color = Color(0.15, 0.15, 0.15)
	add_child(dark)

	var gray := _texture(32, func(_p: Vector2) -> Color: return Color(0.6, 0.6, 0.6))
	for i in int(query.get("layers", "1")):
		_sprite(gray, Vector2.ZERO, Vector2(640, 360))

	var bumps := CanvasTexture.new()
	bumps.diffuse_texture = gray
	bumps.normal_texture = _texture(32, func(p: Vector2) -> Color:
		var n := Vector3(p.x, -p.y, 1.0).normalized()
		return Color(n.x * 0.5 + 0.5, n.y * 0.5 + 0.5, n.z * 0.5 + 0.5))
	_sprite(bumps, Vector2(40, 40), Vector2(200, 130))

	var shader := Shader.new()
	shader.code = "shader_type canvas_item;\nvoid light() { LIGHT = vec4(LIGHT_COLOR.rgb * COLOR.rgb * LIGHT_ENERGY * vec3(1.0, 0.6, 0.3), LIGHT_COLOR.a); }"
	var material_ := ShaderMaterial.new()
	material_.shader = shader
	_sprite(gray, Vector2(400, 40), Vector2(200, 130)).material = material_

	var masked := _sprite(gray, Vector2(40, 200), Vector2(200, 130))
	masked.light_mask = 2

	for i in 6:
		_sprite(gray, Vector2(300 + i * 50, 300), Vector2(30, 30)).self_modulate = Color(1.4, 1.4, 1.4)

	var falloff := _texture(128, func(p: Vector2) -> Color:
		var v := clampf(1.0 - p.length(), 0.0, 1.0)
		return Color(v, v, v, v))

	for at in [Vector2(150, 110), Vector2(320, 180), Vector2(470, 250)]:
		var occluder := LightOccluder2D.new()
		var polygon := OccluderPolygon2D.new()
		polygon.polygon = PackedVector2Array([Vector2(-8, -8), Vector2(8, -8), Vector2(8, 8), Vector2(-8, 8)])
		occluder.occluder = polygon
		occluder.position = at
		add_child(occluder)

	var columns := ceili(sqrt(count * 16.0 / 9.0))
	var rows := ceili(float(count) / columns)
	# `count` lights which reach the background, then two which it does not answer to.
	for i in count + 2:
		var light := PointLight2D.new()
		light.texture = falloff
		light.texture_scale = 2.0
		light.position = Vector2((i % columns + 0.5) * 640.0 / columns, (i / columns + 0.5) * 360.0 / rows)
		light.color = Color.from_hsv(fmod(i * 0.137, 1.0), 0.6, 1.0)
		light.energy = 0.45
		light.range_item_cull_mask = 3
		light.shadow_enabled = i % 4 == 1
		light.shadow_item_cull_mask = 1
		match i % 16:
			3:
				light.blend_mode = Light2D.BLEND_MODE_SUB
				light.energy = 0.2
			6:
				light.blend_mode = Light2D.BLEND_MODE_MIX
				light.energy = 0.3
		if i == count:
			light.range_item_cull_mask = 2 # The masked sprite only.
			light.position = Vector2(140, 265)
			light.color = Color.RED
			light.energy = 1.0
		elif i == count + 1:
			light.range_z_min = 5 # Nothing here has that z.
			light.position = Vector2(320, 180)
			light.color = Color.WHITE
			light.energy = 2.0
		add_child(light)
