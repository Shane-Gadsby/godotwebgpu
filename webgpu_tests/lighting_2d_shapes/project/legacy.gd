extends Node2D
# An old style scene: textured lights with a scale, an offset, blend modes, a shadow and a height, and none of the properties
# PointLight2D.shape added. It uses nothing newer than Godot 4.4, so a binary built before the shape property can draw it, and
# run.sh compares the two renders pixel for pixel. Run as legacy.tscn it saves its own screenshot: "-- shots=<dir>".


func _ready() -> void:
	var gradient := Gradient.new()
	gradient.set_color(0, Color.WHITE)
	gradient.set_color(1, Color.BLACK)
	var texture := GradientTexture2D.new()
	texture.gradient = gradient
	texture.fill = GradientTexture2D.FILL_RADIAL
	texture.fill_from = Vector2(0.5, 0.5)
	texture.fill_to = Vector2(0.5, 0.0)
	texture.width = 200
	texture.height = 200
	var light := PointLight2D.new()
	light.texture = texture
	light.texture_scale = 1.5
	light.offset = Vector2(10, -5)
	light.position = Vector2(300, 250)
	light.shadow_enabled = true
	light.height = 40
	add_child(light)
	var second := PointLight2D.new()
	second.texture = texture
	second.position = Vector2(520, 360)
	second.color = Color(1, 0.6, 0.3)
	second.blend_mode = Light2D.BLEND_MODE_MIX
	second.energy = 0.8
	add_child(second)
	var third := PointLight2D.new()
	third.texture = texture
	third.position = Vector2(560, 150)
	third.blend_mode = Light2D.BLEND_MODE_SUB
	third.energy = 0.5
	add_child(third)
	var occluder := LightOccluder2D.new()
	var polygon := OccluderPolygon2D.new()
	polygon.polygon = PackedVector2Array([Vector2(-20, -30), Vector2(20, -30), Vector2(20, 30), Vector2(-20, 30)])
	occluder.occluder = polygon
	occluder.position = Vector2(400, 260)
	add_child(occluder)
	if get_parent() == get_tree().root:
		# On its own: a dark canvas and a mid grey, striped item to light. (main.gd supplies its own.)
		var modulate := CanvasModulate.new()
		modulate.color = Color(0.15, 0.15, 0.2)
		add_child(modulate)
		for i in 8:
			var stripe := ColorRect.new()
			stripe.color = Color(0.9, 0.9, 0.9) if i % 2 == 0 else Color(0.5, 0.55, 0.7)
			stripe.position = Vector2(0, i * 75)
			stripe.size = Vector2(800, 75)
			add_child(stripe)
		_save.call_deferred()


func _save() -> void:
	for i in 6:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	var dir := ""
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("shots="):
			dir = arg.substr(6)
	var image := get_viewport().get_texture().get_image()
	image.save_png(dir.path_join("legacy.png"))
	print("[SHAPES] saved legacy %s" % image.get_size())
	get_tree().quit()
