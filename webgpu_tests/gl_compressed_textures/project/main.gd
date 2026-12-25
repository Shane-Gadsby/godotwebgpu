extends Node2D
# Loads one texture of each compression kind, then prints what it cost and what it draws (run.mjs reads the lines).

# Name, file. Each is a CompressedTexture2D with an S3TC/BPTC variant and an ETC2/ASTC one.
const TEXTURES := [["albedo", "res://albedo.png"], ["normal", "res://normal.png"], ["hq", "res://hq.png"], ["hdr", "res://hdr.hdr"]]


func _ready() -> void:
	await get_tree().process_frame
	await get_tree().process_frame
	var features := PackedStringArray()
	for feature in ["s3tc", "rgtc", "bptc", "etc2", "astc", "astc_hdr"]:
		if RenderingServer.has_os_feature(feature):
			features.push_back(feature)
	print("GLCT features ", ",".join(features))
	var held: Array[Texture2D] = []
	var total_usec := 0
	var total_bytes := 0
	for i in TEXTURES.size():
		var before := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED)
		var start := Time.get_ticks_usec()
		var texture: Texture2D = load(TEXTURES[i][1])
		var usec := Time.get_ticks_usec() - start
		var bytes := RenderingServer.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED) - before
		held.push_back(texture)
		total_usec += usec
		total_bytes += bytes
		print("GLCT load %s usec=%d bytes=%d" % [TEXTURES[i][0], usec, bytes])
		var sprite := Sprite2D.new()
		sprite.texture = texture
		sprite.centered = false
		sprite.scale = Vector2(200, 150) / texture.get_size()
		sprite.position = Vector2(i % 2, i / 2) * Vector2(200, 150)
		add_child(sprite)
	print("GLCT total usec=%d bytes=%d" % [total_usec, total_bytes])
	for _frame in 3:
		await get_tree().process_frame
	await RenderingServer.frame_post_draw
	var image := get_viewport().get_texture().get_image()
	while image == null or image.is_empty():
		await get_tree().process_frame
		image = get_viewport().get_texture().get_image()
	for i in TEXTURES.size():
		var origin := Vector2i(i % 2 * 200, i / 2 * 150)
		var colors := PackedStringArray()
		for x in [50, 150]:
			var at := (Vector2(origin + Vector2i(x, 75)) * Vector2(image.get_size()) / get_viewport_rect().size)
			var c := image.get_pixelv(Vector2i(at))
			colors.push_back("%d,%d,%d" % [c.r8, c.g8, c.b8])
		print("GLCT pixel %s %s" % [TEXTURES[i][0], " ".join(colors)])
	print("GLCT DONE")
